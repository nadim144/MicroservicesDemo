// InventoryService.cpp : Stateless PostgreSQL-backed inventory service (ISO C++14 + libpq)

#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif
#include <libpq-fe.h>
#include "httplib.h"
#include "json.hpp"

using json = nlohmann::json;

namespace
{
    volatile std::sig_atomic_t g_shutdown_requested = 0;

    void handle_signal(int)
    {
        g_shutdown_requested = 1;
    }

#ifdef _WIN32
    BOOL WINAPI console_ctrl_handler(DWORD ctrl_type)
    {
        switch (ctrl_type)
        {
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
        case CTRL_CLOSE_EVENT:
        case CTRL_SHUTDOWN_EVENT:
            g_shutdown_requested = 1;
            return TRUE;
        default:
            return FALSE;
        }
    }
#endif
}

std::string get_env_or_default(const char* name, const std::string& fallback)
{
    const char* val = std::getenv(name);
    return (val && *val) ? std::string(val) : fallback;
}

// RAII wrapper so PGconn* always closes automatically
struct PgConnGuard
{
    PGconn* conn;
    explicit PgConnGuard(const std::string& conn_str) : conn(PQconnectdb(conn_str.c_str())) {}
    ~PgConnGuard() { if (conn) PQfinish(conn); }
    bool ok() const { return conn && PQstatus(conn) == CONNECTION_OK; }
    std::string error() const { return conn ? PQerrorMessage(conn) : "Null PGconn"; }
};

int main()
{
    int port = std::stoi(get_env_or_default("PORT", "5001"));
    std::string db_conn_str = get_env_or_default(
        "INVENTORY_DB_CONN",
        "postgresql://postgres:Admin@localhost:5432/inventory_db"
    );

    {
        PgConnGuard test_db(db_conn_str);
        if (!test_db.ok())
        {
            std::cerr << "[InventoryService] Startup DB connection failed: " << test_db.error() << "\n";
            return 1;
        }
        std::cout << "[InventoryService] Connected to PostgreSQL: " << PQdb(test_db.conn) << "\n";
    }

    httplib::Server InventoryService;

    // 0. GET /health -> Azure readiness/liveness probe
    InventoryService.Get("/health", [&](const httplib::Request&, httplib::Response& res)
        {
            PgConnGuard db(db_conn_str);
            if (!db.ok())
            {
                res.status = 503;
                res.set_content(json{ {"status", "DOWN"}, {"error", db.error()} }.dump(4), "application/json");
                return;
            }
            PGresult* r = PQexec(db.conn, "SELECT 1");
            bool healthy = (PQresultStatus(r) == PGRES_TUPLES_OK);
            PQclear(r);

            res.status = healthy ? 200 : 503;
            res.set_content(json{ {"status", healthy ? "UP" : "DOWN"}, {"database", healthy ? "connected" : "error"} }.dump(4), "application/json");
        });

    // 1. GET /stock or GET /stock?item=Gaming%20Mouse
    InventoryService.Get("/stock", [&](const httplib::Request& req, httplib::Response& res)
        {
            PgConnGuard db(db_conn_str);
            if (!db.ok())
            {
                res.status = 500;
                res.set_content(json{ {"error", db.error()} }.dump(4), "application/json");
                return;
            }

            if (req.has_param("item"))
            {
                std::string item = req.get_param_value("item");
                const char* paramValues[1] = { item.c_str() };

                PGresult* r = PQexecParams(
                    db.conn,
                    "SELECT item_name, available_quantity FROM products WHERE item_name = $1",
                    1, nullptr, paramValues, nullptr, nullptr, 0
                );

                if (PQresultStatus(r) != PGRES_TUPLES_OK)
                {
                    std::string err = PQerrorMessage(db.conn);
                    PQclear(r);
                    res.status = 500;
                    res.set_content(json{ {"error", err} }.dump(4), "application/json");
                    return;
                }

                if (PQntuples(r) == 0)
                {
                    PQclear(r);
                    res.status = 404;
                    res.set_content(json{ {"error", "Item not found"}, {"item", item} }.dump(4), "application/json");
                    return;
                }

                std::string name = PQgetvalue(r, 0, 0);
                int qty = std::stoi(PQgetvalue(r, 0, 1));
                PQclear(r);

                json response_json =
                {
                    {"item", name},
                    {"in_stock", qty > 0},
                    {"available_quantity", qty}
                };
                res.set_content(response_json.dump(4), "application/json");
            }
            else
            {
                PGresult* r = PQexec(db.conn, "SELECT item_name, available_quantity FROM products ORDER BY item_name");
                if (PQresultStatus(r) != PGRES_TUPLES_OK)
                {
                    std::string err = PQerrorMessage(db.conn);
                    PQclear(r);
                    res.status = 500;
                    res.set_content(json{ {"error", err} }.dump(4), "application/json");
                    return;
                }

                json all_items = json::array();
                int rows = PQntuples(r);
                for (int i = 0; i < rows; ++i)
                {
                    std::string name = PQgetvalue(r, i, 0);
                    int qty = std::stoi(PQgetvalue(r, i, 1));
                    all_items.push_back({
                        {"item", name},
                        {"in_stock", qty > 0},
                        {"available_quantity", qty}
                        });
                }
                PQclear(r);
                res.set_content(json{ {"catalog", all_items} }.dump(4), "application/json");
            }
        });

    // 2. POST /reserve -> Atomically check & deduct stock (supports single item or "items" array)
    InventoryService.Post("/reserve", [&](const httplib::Request& req, httplib::Response& res)
        {
            try
            {
                json request_json = json::parse(req.body);
                bool is_batch = request_json.contains("items");
                std::map<std::string, int> requested_totals;

                if (is_batch)
                {
                    const auto& items_arr = request_json.at("items");
                    if (!items_arr.is_array() || items_arr.empty())
                    {
                        res.status = 400;
                        res.set_content(json{ {"reserved", false}, {"error", "'items' must be a non-empty array"} }.dump(4), "application/json");
                        return;
                    }

                    for (const auto& entry : items_arr)
                    {
                        std::string item = entry.at("item").get<std::string>();
                        int qty = entry.at("quantity").get<int>();
                        if (qty <= 0)
                        {
                            res.status = 400;
                            res.set_content(json{ {"reserved", false}, {"error", "Quantity must be greater than 0"}, {"item", item} }.dump(4), "application/json");
                            return;
                        }
                        requested_totals[item] += qty;
                    }
                }
                else
                {
                    std::string item = request_json.at("item").get<std::string>();
                    int qty = request_json.at("quantity").get<int>();
                    if (qty <= 0)
                    {
                        res.status = 400;
                        res.set_content(json{ {"reserved", false}, {"error", "Quantity must be greater than 0"} }.dump(4), "application/json");
                        return;
                    }
                    requested_totals[item] = qty;
                }

                PgConnGuard db(db_conn_str);
                if (!db.ok())
                {
                    res.status = 500;
                    res.set_content(json{ {"error", db.error()} }.dump(4), "application/json");
                    return;
                }

                PGresult* begin_res = PQexec(db.conn, "BEGIN");
                PQclear(begin_res);

                std::map<std::string, int> new_stocks;

                // Lock and validate all requested items in sorted order to prevent deadlocks
                for (const auto& kv : requested_totals)
                {
                    const std::string& item = kv.first;
                    int requested_qty = kv.second;

                    const char* selectParams[1] = { item.c_str() };
                    PGresult* r = PQexecParams(
                        db.conn,
                        "SELECT available_quantity FROM products WHERE item_name = $1 FOR UPDATE",
                        1, nullptr, selectParams, nullptr, nullptr, 0
                    );

                    if (PQresultStatus(r) != PGRES_TUPLES_OK || PQntuples(r) == 0)
                    {
                        bool not_found = (PQresultStatus(r) == PGRES_TUPLES_OK && PQntuples(r) == 0);
                        std::string err = not_found ? "Item does not exist in catalog" : PQerrorMessage(db.conn);
                        PQclear(r);
                        PQclear(PQexec(db.conn, "ROLLBACK"));
                        res.status = not_found ? 404 : 500;
                        res.set_content(json{ {"reserved", false}, {"error", err}, {"item", item} }.dump(4), "application/json");
                        return;
                    }

                    int current_stock = std::stoi(PQgetvalue(r, 0, 0));
                    PQclear(r);

                    if (current_stock < requested_qty)
                    {
                        PQclear(PQexec(db.conn, "ROLLBACK"));
                        res.status = 400;
                        res.set_content(json{
                            {"reserved", false},
                            {"error", "Not enough stock"},
                            {"item", item},
                            {"available_quantity", current_stock}
                            }.dump(4), "application/json");
                        return;
                    }

                    new_stocks[item] = current_stock - requested_qty;
                }

                // All items validated; now deduct stock for each item
                for (const auto& kv : new_stocks)
                {
                    std::string new_stock_str = std::to_string(kv.second);
                    const char* updateParams[2] = { new_stock_str.c_str(), kv.first.c_str() };

                    PGresult* upd = PQexecParams(
                        db.conn,
                        "UPDATE products SET available_quantity = $1 WHERE item_name = $2",
                        2, nullptr, updateParams, nullptr, nullptr, 0
                    );
                    if (PQresultStatus(upd) != PGRES_COMMAND_OK)
                    {
                        std::string err = PQerrorMessage(db.conn);
                        PQclear(upd);
                        PQclear(PQexec(db.conn, "ROLLBACK"));
                        res.status = 500;
                        res.set_content(json{ {"reserved", false}, {"error", err} }.dump(4), "application/json");
                        return;
                    }
                    PQclear(upd);

                    std::cout << "[InventoryService] Reserved " << requested_totals[kv.first]
                        << "x " << kv.first << ". Remaining: " << kv.second << "\n";
                }

                PQclear(PQexec(db.conn, "COMMIT"));

                if (!is_batch)
                {
                    const auto& only_item = *new_stocks.begin();
                    json ok_json =
                    {
                        {"reserved", true},
                        {"item", only_item.first},
                        {"remaining_stock", only_item.second}
                    };
                    res.set_content(ok_json.dump(4), "application/json");
                }
                else
                {
                    json items_res = json::array();
                    for (const auto& kv : new_stocks)
                    {
                        items_res.push_back({
                            {"item", kv.first},
                            {"quantity_reserved", requested_totals[kv.first]},
                            {"remaining_stock", kv.second}
                            });
                    }
                    json ok_json =
                    {
                        {"reserved", true},
                        {"items", items_res}
                    };
                    res.set_content(ok_json.dump(4), "application/json");
                }
            }
            catch (const json::exception& e)
            {
                res.status = 400;
                res.set_content(json{ {"error", e.what()} }.dump(4), "application/json");
            }
        });

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);
#ifdef _WIN32
    SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
#endif

    std::atomic<bool> server_stopped{ false };
    std::thread shutdown_watcher([&]()
        {
            while (!server_stopped.load())
            {
                if (g_shutdown_requested)
                {
                    std::cout << "[InventoryService] Shutdown signal received. Draining in-flight requests...\n";
                    InventoryService.stop();
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        });

    std::cout << "InventoryService listening on http://0.0.0.0:" << port << " ...\n";
    InventoryService.listen("0.0.0.0", port);

    server_stopped.store(true);
    if (shutdown_watcher.joinable())
    {
        shutdown_watcher.join();
    }
    std::cout << "[InventoryService] Shutdown complete.\n";
    return 0;
}
