// InventoryService.cpp : Multi-item inventory management on port 5001

#define WIN32_LEAN_AND_MEAN
#include <iostream>
#include <mutex>
#include <string>
#include <unordered_map>
#include "httplib.h"
#include "json.hpp"

using json = nlohmann::json;

int main()
{
	httplib::Server InventoryService;
	std::mutex stock_mutex;

	// Multi-item in-memory catalog
	std::unordered_map<std::string, int> inventory =
	{
		{"Mechanical Keyboard", 10},
		{"Gaming Mouse", 15},
		{"USB-C Hub", 8}
	};

	// 1. GET /stock or GET /stock?item=Gaming%20Mouse
	InventoryService.Get("/stock", [&](const httplib::Request& req, httplib::Response& res)
		{
			std::lock_guard<std::mutex> lock(stock_mutex);

			if (req.has_param("item"))
			{
				std::string item = req.get_param_value("item");
				auto it = inventory.find(item);

				if (it == inventory.end())
				{
					res.status = 404;
					res.set_content(json{ {"error", "Item not found"}, {"item", item} }.dump(4), "application/json");
					return;
				}

				json response_json =
				{
					{"item", it->first},
					{"in_stock", it->second > 0},
					{"available_quantity", it->second}
				};
				res.set_content(response_json.dump(4), "application/json");
			}
			else
			{
				// Return all items if no ?item= query parameter is provided
				json all_items = json::array();
				for (const auto& pair : inventory)
				{
					all_items.push_back({
						{"item", pair.first},
						{"in_stock", pair.second > 0},
						{"available_quantity", pair.second}
						});
				}
				res.set_content(json{ {"catalog", all_items} }.dump(4), "application/json");
			}
		});

	// 2. POST /reserve -> Check & deduct stock for a specific item
	InventoryService.Post("/reserve", [&](const httplib::Request& req, httplib::Response& res)
		{
			try
			{
				json request_json = json::parse(req.body);
				std::string item = request_json.at("item").get<std::string>();
				int requested_qty = request_json.at("quantity").get<int>();

				if (requested_qty <= 0)
				{
					res.status = 400;
					res.set_content(json{ {"reserved", false}, {"error", "Quantity must be greater than 0"} }.dump(4), "application/json");
					return;
				}

				std::lock_guard<std::mutex> lock(stock_mutex);
				auto it = inventory.find(item);

				if (it == inventory.end())
				{
					res.status = 404;
					res.set_content(json{ {"reserved", false}, {"error", "Item does not exist in catalog"} }.dump(4), "application/json");
					return;
				}

				if (it->second >= requested_qty)
				{
					it->second -= requested_qty;

					std::cout << "[InventoryService] Reserved " << requested_qty
						<< "x " << item << ". Remaining: " << it->second << "\n";

					json ok_json =
					{
						{"reserved", true},
						{"item", item},
						{"remaining_stock", it->second}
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
						{"available_quantity", it->second}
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
