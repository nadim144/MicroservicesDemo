// OrderService.cpp : This file contains the 'main' function. Program execution begins and ends there.
//

// OrderService.cpp : Order creation & order history tracking on port 5002

#define WIN32_LEAN_AND_MEAN
#include <atomic>
#include <iostream>
#include <mutex>
#include <string>
#include <vector>
#include "httplib.h"
#include "json.hpp"

using json = nlohmann::json;

int main()
{
	httplib::Server OrderService;
	std::mutex orders_mutex;
	std::vector<json> order_history;
	std::atomic<int> order_counter{ 1001 };

	// 1. POST /order -> Place a new order and record it
	OrderService.Post("/order", [&](const httplib::Request& req, httplib::Response& res)
		{
			try
			{
				json order = json::parse(req.body);
				std::string item = order.at("item").get<std::string>();
				int qty = order.at("quantity").get<int>();

				if (qty <= 0)
				{
					res.status = 400;
					res.set_content(json{ {"status", "REJECTED"}, {"reason", "Quantity must be greater than 0"} }.dump(4), "application/json");
					return;
				}

				std::cout << "[OrderService] New order for " << qty << "x " << item << "\n";

				json reserve_order =
				{
					{"item", item},
					{"quantity", qty}
				};

				httplib::Client InventoryService("localhost", 5001);
				//InventoryService.set_connection_timeout(2);
				httplib::Result inventory_response = InventoryService.Post("/reserve", reserve_order.dump(), "application/json");

				if (!inventory_response)
				{
					res.status = 503;
					res.set_content(json{ {"error", "InventoryService unreachable"} }.dump(4), "application/json");
					return;
				}

				json inventory_response_json = json::parse(inventory_response->body);

				if (inventory_response->status == 200 && inventory_response_json.value("reserved", false))
				{
					std::string new_id = "ORD-" + std::to_string(order_counter.fetch_add(1));

					json order_record =
					{
						{"order_id", new_id},
						{"status", "CONFIRMED"},
						{"item", item},
						{"quantity_ordered", qty}
					};

					// Save to thread-safe order history
					{
						std::lock_guard<std::mutex> lock(orders_mutex);
						order_history.push_back(order_record);
					}

					json response_payload = order_record;
					response_payload["warehouse_remaining"] = inventory_response_json["remaining_stock"];

					res.status = 201; // 201 Created
					res.set_content(response_payload.dump(4), "application/json");
				}
				else
				{
					res.status = 400;
					json order_rejected =
					{
						{"status", "REJECTED"},
						{"reason", inventory_response_json.value("error", "Unknown error")}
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

	// 2. GET /orders -> Retrieve all confirmed orders
	OrderService.Get("/orders", [&](const httplib::Request& req, httplib::Response& res)
		{
			std::lock_guard<std::mutex> lock(orders_mutex);
			json response =
			{
				{"total_orders", order_history.size()},
				{"orders", order_history}
			};
			res.set_content(response.dump(4), "application/json");
		});

	// 3. GET /orders/:id -> Retrieve a specific order by ID (e.g., /orders/ORD-1001)
	OrderService.Get(R"(/orders/([A-Za-z0-9\-]+))", [&](const httplib::Request& req, httplib::Response& res)
		{
			std::string requested_id = req.matches[1];
			std::lock_guard<std::mutex> lock(orders_mutex);

			for (const auto& record : order_history)
			{
				if (record["order_id"] == requested_id)
				{
					res.set_content(record.dump(4), "application/json");
					return;
				}
			}

			res.status = 404;
			res.set_content(json{ {"error", "Order not found"}, {"order_id", requested_id} }.dump(4), "application/json");
		});

	std::cout << "OrderService listening on http://localhost:5002 ...\n";
	OrderService.listen("0.0.0.0", 5002);
	return 0;
}
