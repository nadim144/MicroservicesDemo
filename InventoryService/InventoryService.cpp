// InventoryService.cpp : This file contains the 'main' function. Program execution begins and ends there.
//

#define WIN32_LEAN_AND_MEAN
#include <iostream>
#include <mutex>
#include <string>
#include "httplib.h"
#include "json.hpp"

using json = nlohmann::json;

int main()
{
    httplib::Server InventoryService;
    std::mutex stock_mutex; // Protects in-memory stock across httplib worker threads
    int stock = 10;         // Hardcoded initial stock for "Mechanical Keyboard"

    // 1. GET /stock -> Return current in-memory stock
    InventoryService.Get("/stock", [&](const httplib::Request& req, httplib::Response& res)
        {
            std::lock_guard<std::mutex> lock(stock_mutex);
            std::string item = "Mechanical Keyboard";

            json response_json =
            {
                {"item", item},
                {"in_stock", stock > 0},
                {"available_quantity", stock}
            };
            res.set_content(response_json.dump(4), "application/json");
        });

    // 2. POST /reserve -> Check & deduct in-memory stock
    InventoryService.Post("/reserve", [&](const httplib::Request& req, httplib::Response& res)
        {
            try
            {
                json request_json = json::parse(req.body);
                std::string item = request_json.value("item", "Mechanical Keyboard");
                int requested_qty = request_json.at("quantity").get<int>();

                std::lock_guard<std::mutex> lock(stock_mutex);

                if (stock >= requested_qty)
                {
                    stock -= requested_qty;

                    std::cout << "[InventoryService] Reserved " << requested_qty
                        << "x " << item << ". Remaining: " << stock << "\n";

                    json ok_json =
                    {
                        {"reserved", true},
                        {"remaining_stock", stock}
                    };
                    res.set_content(ok_json.dump(4), "application/json");
                }
                else
                {
                    res.status = 400;
                    json err_json =
                    {
                        {"reserved", false},
                        {"error", "Not enough stock"},
                        {"available_quantity", stock}
                    };
                    res.set_content(err_json.dump(4), "application/json");
                }
            }
            catch (const json::exception& e)
            {
                res.status = 400;
                res.set_content(json{ {"error", e.what()} }.dump(4), "application/json");
            }
        });

    std::cout << "InventoryService listening on http://localhost:5001 ...\n";
    InventoryService.listen("0.0.0.0", 5001);
    return 0;
}
