// OrderService.cpp : This file contains the 'main' function. Program execution begins and ends there.
//

#define WIN32_LEAN_AND_MEAN
#include <iostream>
#include <string>
#include "httplib.h"
#include "json.hpp"

using json = nlohmann::json;

int main()
{
    httplib::Server OrderService;

    OrderService.Post("/order", [](const httplib::Request& req, httplib::Response& res)
        {
            try
            {
                json order = json::parse(req.body);
                std::string item = order.value("item", "Unknown Item");
                int qty = order.at("quantity").get<int>();

                std::cout << "[OrderService] New order for " << qty << "x " << item << "\n";

                // Synchronous call to InventoryService (must succeed before confirming order)
                json reserve_order =
                {
                    {"item", item},
                    {"quantity", qty}
                };

                httplib::Client InventoryService("localhost", 5001);
                httplib::Result inventory_response = InventoryService.Post("/reserve", reserve_order.dump(), "application/json");

                if (!inventory_response)
                {
                    res.status = 503;
                    res.set_content(json{ {"error", "InventoryService unreachable"} }.dump(4), "application/json");
                    return;
                }

                json ininventory_response_json = json::parse(inventory_response->body);

                if (inventory_response->status == 200 && ininventory_response_json.value("reserved", false))
                {
                    json order_confirmation =
                    {
                        {"status", "CONFIRMED"},
                        {"item", item},
                        {"quantity_ordered", qty},
                        {"warehouse_remaining", ininventory_response_json["remaining_stock"]}
                    };

                    res.set_content(order_confirmation.dump(4), "application/json");
                }
                else
                {
                    res.status = 400;
                    json order_rejected =
                    {
                        {"status", "REJECTED"},
                        {"reason", ininventory_response_json.value("error", "Unknown error")}
                    };
                    res.set_content(order_rejected.dump(4), "application/json");
                }
            }
            catch (const json::exception& e)
            {
                res.status = 400;
                res.set_content(json{ {"error", e.what()} }.dump(4), "application/json");
            }
        });

    std::cout << "OrderService listening on http://localhost:5002 ...\n";
    OrderService.listen("0.0.0.0", 5002);
    return 0;
}
