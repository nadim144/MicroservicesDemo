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
    httplib::Server svr;

    svr.Post("/order", [](const httplib::Request& req, httplib::Response& res)
        {
            try
            {
                json user_order = json::parse(req.body);
                std::string item = user_order.value("item", "Unknown Item");
                int qty = user_order.at("quantity").get<int>();

                std::cout << "[OrderService] New order for " << qty << "x " << item << "\n";

                // Synchronous call to InventoryService (must succeed before confirming order)
                json reserve_payload =
                {
                    {"item", item},
                    {"quantity", qty}
                };

                httplib::Client cli("localhost", 5001);
                httplib::Result inv_res = cli.Post("/reserve", reserve_payload.dump(), "application/json");

                if (!inv_res)
                {
                    res.status = 503;
                    res.set_content(json{ {"error", "InventoryService unreachable"} }.dump(4), "application/json");
                    return;
                }

                json inv_json = json::parse(inv_res->body);

                if (inv_res->status == 200 && inv_json.value("reserved", false))
                {
                    json order_confirmation =
                    {
                        {"status", "CONFIRMED"},
                        {"item", item},
                        {"quantity_ordered", qty},
                        {"warehouse_remaining", inv_json["remaining_stock"]}
                    };

                    res.set_content(order_confirmation.dump(4), "application/json");
                }
                else
                {
                    res.status = 400;
                    json order_rejected =
                    {
                        {"status", "REJECTED"},
                        {"reason", inv_json.value("error", "Unknown error")}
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
    svr.listen("0.0.0.0", 5002);
    return 0;
}
