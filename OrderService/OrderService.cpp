// OrderService.cpp : Stateless PostgreSQL-backed order service (ISO C++14 + libpq)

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
    int port = std::stoi(get_env_or_default("PORT", "5002"));
    std::string inventory_host = get_env_or_default("INVENTORY_HOST", "localhost");
    int inventory_port = std::stoi(get_env_or_default("INVENTORY_PORT", "5001"));
    std::string db_conn_str = get_env_or_default(
        "ORDERS_DB_CONN",
        "postgresql://postgres:Admin@localhost:5432/orders_db"
    );

    {
        PgConnGuard test_db(db_conn_str);
        if (!test_db.ok())
        {
            std::cerr << "[OrderService] Startup DB connection failed: " << test_db.error() << "\n";
            return 1;
        }
        std::cout << "[OrderService] Connected to PostgreSQL: " << PQdb(test_db.conn) << "\n";

        PGresult* init_res = PQexec(
            test_db.conn,
            "CREATE TABLE IF NOT EXISTS order_items ("
            "id SERIAL PRIMARY KEY, "
            "order_id TEXT NOT NULL, "
            "item TEXT NOT NULL, "
            "quantity_ordered INT NOT NULL)"
        );
        if (PQresultStatus(init_res) != PGRES_COMMAND_OK)
        {
            std::cerr << "[OrderService] Failed to ensure order_items table: " << PQerrorMessage(test_db.conn) << "\n";
            PQclear(init_res);
            return 1;
        }
        PQclear(init_res);
    }

    httplib::Server OrderService;

    // 0. GET /health -> Azure readiness/liveness probe
    OrderService.Get("/health", [&](const httplib::Request&, httplib::Response& res)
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

    // 1. POST /order -> Reserve stock and persist order in PostgreSQL (supports single item or "items" array)
    OrderService.Post("/order", [&](const httplib::Request& req, httplib::Response& res)
        {
            try
            {
                json order = json::parse(req.body);
                bool is_batch = order.contains("items");
                std::vector<std::pair<std::string, int>> order_items;
                int total_qty = 0;

                if (is_batch)
                {
                    const auto& items_arr = order.at("items");
                    if (!items_arr.is_array() || items_arr.empty())
                    {
                        res.status = 400;
                        res.set_content(json{ {"status", "REJECTED"}, {"reason", "'items' must be a non-empty array"} }.dump(4), "application/json");
                        return;
                    }

                    for (const auto& entry : items_arr)
                    {
                        std::string item = entry.at("item").get<std::string>();
                        int qty = entry.at("quantity").get<int>();
                        if (qty <= 0)
                        {
                            res.status = 400;
                            res.set_content(json{ {"status", "REJECTED"}, {"reason", "Quantity must be greater than 0"}, {"item", item} }.dump(4), "application/json");
                            return;
                        }
                        order_items.emplace_back(item, qty);
                        total_qty += qty;
                    }
                    std::cout << "[OrderService] New multi-item order (" << order_items.size() << " line items, total qty " << total_qty << ")\n";
                }
                else
                {
                    std::string item = order.at("item").get<std::string>();
                    int qty = order.at("quantity").get<int>();
                    if (qty <= 0)
                    {
                        res.status = 400;
                        res.set_content(json{ {"status", "REJECTED"}, {"reason", "Quantity must be greater than 0"} }.dump(4), "application/json");
                        return;
                    }
                    order_items.emplace_back(item, qty);
                    total_qty = qty;
                    std::cout << "[OrderService] New order for " << qty << "x " << item << "\n";
                }

                json reserve_payload;
                if (is_batch)
                {
                    json arr = json::array();
                    for (const auto& p : order_items)
                    {
                        arr.push_back({ {"item", p.first}, {"quantity", p.second} });
                    }
                    reserve_payload = { {"items", arr} };
                }
                else
                {
                    reserve_payload = {
                        {"item", order_items[0].first},
                        {"quantity", order_items[0].second}
                    };
                }

                httplib::Client InventoryService(inventory_host, inventory_port);
                //InventoryService.set_connection_timeout(2);
                //InventoryService.set_read_timeout(5);

                httplib::Result inventory_response = InventoryService.Post("/reserve", reserve_payload.dump(), "application/json");

                if (!inventory_response)
                {
                    res.status = 503;
                    res.set_content(json{ {"error", "InventoryService unreachable"} }.dump(4), "application/json");
                    return;
                }

                json inventory_response_json = json::parse(inventory_response->body);

                if (inventory_response->status == 200 && inventory_response_json.value("reserved", false))
                {
                    PgConnGuard db(db_conn_str);
                    if (!db.ok())
                    {
                        res.status = 500;
                        res.set_content(json{ {"error", db.error()} }.dump(4), "application/json");
                        return;
                    }

                    PGresult* begin_res = PQexec(db.conn, "BEGIN");
                    PQclear(begin_res);

                    // Fetch next persistent sequence ID (ORD-1001, ORD-1002, ...)
                    PGresult* seq_res = PQexec(db.conn, "SELECT nextval('order_id_seq')");
                    if (PQresultStatus(seq_res) != PGRES_TUPLES_OK)
                    {
                        std::string err = PQerrorMessage(db.conn);
                        PQclear(seq_res);
                        PQclear(PQexec(db.conn, "ROLLBACK"));
                        res.status = 500;
                        res.set_content(json{ {"error", err} }.dump(4), "application/json");
                        return;
                    }
                    std::string new_id = std::string("ORD-") + PQgetvalue(seq_res, 0, 0);
                    PQclear(seq_res);

                    std::string summary_item;
                    if (!is_batch)
                    {
                        summary_item = order_items[0].first;
                    }
                    else
                    {
                        for (size_t i = 0; i < order_items.size(); ++i)
                        {
                            if (i > 0) summary_item += ", ";
                            summary_item += order_items[i].first + " (x" + std::to_string(order_items[i].second) + ")";
                        }
                    }

                    std::string qty_str = std::to_string(total_qty);
                    const char* insertParams[4] = { new_id.c_str(), "CONFIRMED", summary_item.c_str(), qty_str.c_str() };

                    PGresult* ins_res = PQexecParams(
                        db.conn,
                        "INSERT INTO orders (order_id, status, item, quantity_ordered) VALUES ($1, $2, $3, $4)",
                        4, nullptr, insertParams, nullptr, nullptr, 0
                    );

                    if (PQresultStatus(ins_res) != PGRES_COMMAND_OK)
                    {
                        std::string err = PQerrorMessage(db.conn);
                        PQclear(ins_res);
                        PQclear(PQexec(db.conn, "ROLLBACK"));
                        res.status = 500;
                        res.set_content(json{ {"error", err} }.dump(4), "application/json");
                        return;
                    }
                    PQclear(ins_res);

                    if (is_batch)
                    {
                        for (const auto& p : order_items)
                        {
                            std::string item_qty_str = std::to_string(p.second);
                            const char* lineParams[3] = { new_id.c_str(), p.first.c_str(), item_qty_str.c_str() };
                            PGresult* line_res = PQexecParams(
                                db.conn,
                                "INSERT INTO order_items (order_id, item, quantity_ordered) VALUES ($1, $2, $3)",
                                3, nullptr, lineParams, nullptr, nullptr, 0
                            );
                            if (PQresultStatus(line_res) != PGRES_COMMAND_OK)
                            {
                                std::string err = PQerrorMessage(db.conn);
                                PQclear(line_res);
                                PQclear(PQexec(db.conn, "ROLLBACK"));
                                res.status = 500;
                                res.set_content(json{ {"error", err} }.dump(4), "application/json");
                                return;
                            }
                            PQclear(line_res);
                        }
                    }

                    PQclear(PQexec(db.conn, "COMMIT"));

                    if (!is_batch)
                    {
                        json response_payload =
                        {
                            {"order_id", new_id},
                            {"status", "CONFIRMED"},
                            {"item", order_items[0].first},
                            {"quantity_ordered", order_items[0].second},
                            {"warehouse_remaining", inventory_response_json["remaining_stock"]}
                        };
                        res.status = 201;
                        res.set_content(response_payload.dump(4), "application/json");
                    }
                    else
                    {
                        std::map<std::string, int> remaining_by_item;
                        for (const auto& r_item : inventory_response_json["items"])
                        {
                            remaining_by_item[r_item["item"].get<std::string>()] = r_item["remaining_stock"].get<int>();
                        }

                        json items_out = json::array();
                        for (const auto& p : order_items)
                        {
                            items_out.push_back({
                                {"item", p.first},
                                {"quantity_ordered", p.second},
                                {"warehouse_remaining", remaining_by_item[p.first]}
                                });
                        }

                        json response_payload =
                        {
                            {"order_id", new_id},
                            {"status", "CONFIRMED"},
                            {"total_quantity", total_qty},
                            {"items", items_out}
                        };
                        res.status = 201;
                        res.set_content(response_payload.dump(4), "application/json");
                    }
                }
                else
                {
                    res.status = 400;
                    json order_rejected =
                    {
                        {"status", "REJECTED"},
                        {"reason", inventory_response_json.value("error", "Unknown error")}
                    };
                    if (inventory_response_json.contains("item"))
                    {
                        order_rejected["item"] = inventory_response_json["item"];
                    }
                    res.set_content(order_rejected.dump(4), "application/json");
                }
            }
            catch (const json::exception& e)
            {
                res.status = 400;
                res.set_content(json{ {"error", e.what()} }.dump(4), "application/json");
            }
        });

    // 2. GET /orders -> Retrieve all confirmed orders from PostgreSQL
    OrderService.Get("/orders", [&](const httplib::Request&, httplib::Response& res)
        {
            PgConnGuard db(db_conn_str);
            if (!db.ok())
            {
                res.status = 500;
                res.set_content(json{ {"error", db.error()} }.dump(4), "application/json");
                return;
            }

            PGresult* r = PQexec(db.conn, "SELECT order_id, status, item, quantity_ordered FROM orders ORDER BY order_id");
            if (PQresultStatus(r) != PGRES_TUPLES_OK)
            {
                std::string err = PQerrorMessage(db.conn);
                PQclear(r);
                res.status = 500;
                res.set_content(json{ {"error", err} }.dump(4), "application/json");
                return;
            }

            json orders_array = json::array();
            int rows = PQntuples(r);
            for (int i = 0; i < rows; ++i)
            {
                std::string oid = PQgetvalue(r, i, 0);
                json order_obj = {
                    {"order_id", oid},
                    {"status", PQgetvalue(r, i, 1)},
                    {"item", PQgetvalue(r, i, 2)},
                    {"quantity_ordered", std::stoi(PQgetvalue(r, i, 3))}
                };

                const char* itemParams[1] = { oid.c_str() };
                PGresult* ir = PQexecParams(
                    db.conn,
                    "SELECT item, quantity_ordered FROM order_items WHERE order_id = $1 ORDER BY id",
                    1, nullptr, itemParams, nullptr, nullptr, 0
                );
                if (PQresultStatus(ir) == PGRES_TUPLES_OK && PQntuples(ir) > 0)
                {
                    json items_arr = json::array();
                    int irows = PQntuples(ir);
                    for (int j = 0; j < irows; ++j)
                    {
                        items_arr.push_back({
                            {"item", PQgetvalue(ir, j, 0)},
                            {"quantity_ordered", std::stoi(PQgetvalue(ir, j, 1))}
                            });
                    }
                    order_obj["items"] = items_arr;
                }
                PQclear(ir);

                orders_array.push_back(order_obj);
            }
            PQclear(r);

            json response =
            {
                {"total_orders", orders_array.size()},
                {"orders", orders_array}
            };
            res.set_content(response.dump(4), "application/json");
        });

    // 3. GET /orders/:id -> Retrieve a specific order by ID
    OrderService.Get(R"(/orders/([A-Za-z0-9\-]+))", [&](const httplib::Request& req, httplib::Response& res)
        {
            std::string requested_id = req.matches[1];
            PgConnGuard db(db_conn_str);
            if (!db.ok())
            {
                res.status = 500;
                res.set_content(json{ {"error", db.error()} }.dump(4), "application/json");
                return;
            }

            const char* params[1] = { requested_id.c_str() };
            PGresult* r = PQexecParams(
                db.conn,
                "SELECT order_id, status, item, quantity_ordered FROM orders WHERE order_id = $1",
                1, nullptr, params, nullptr, nullptr, 0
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
                res.set_content(json{ {"error", "Order not found"}, {"order_id", requested_id} }.dump(4), "application/json");
                return;
            }
            json record =
            {
                {"order_id", PQgetvalue(r, 0, 0)},
                {"status", PQgetvalue(r, 0, 1)},
                {"item", PQgetvalue(r, 0, 2)},
                {"quantity_ordered", std::stoi(PQgetvalue(r, 0, 3))}
            };
            PQclear(r);

            PGresult* ir = PQexecParams(
                db.conn,
                "SELECT item, quantity_ordered FROM order_items WHERE order_id = $1 ORDER BY id",
                1, nullptr, params, nullptr, nullptr, 0
            );
            if (PQresultStatus(ir) == PGRES_TUPLES_OK && PQntuples(ir) > 0)
            {
                json items_arr = json::array();
                int irows = PQntuples(ir);
                for (int j = 0; j < irows; ++j)
                {
                    items_arr.push_back({
                        {"item", PQgetvalue(ir, j, 0)},
                        {"quantity_ordered", std::stoi(PQgetvalue(ir, j, 1))}
                        });
                }
                record["items"] = items_arr;
            }
            PQclear(ir);

            res.set_content(record.dump(4), "application/json");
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
                    std::cout << "[OrderService] Shutdown signal received. Draining in-flight requests...\n";
                    OrderService.stop();
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        });

    std::cout << "OrderService listening on http://0.0.0.0:" << port << " ...\n";
    OrderService.listen("0.0.0.0", port);

    server_stopped.store(true);
    if (shutdown_watcher.joinable())
    {
        shutdown_watcher.join();
    }
    std::cout << "[OrderService] Shutdown complete.\n";
    return 0;
}