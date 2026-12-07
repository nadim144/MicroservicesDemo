# MicroservicesDemo - Architecture & Documentation

## Tools & Technologies Used

- **Programming Language:** C++ (MSVC `v142` toolset, C++14/C++17)
- **HTTP & Networking Library:** `cpp-httplib` (v0.69.0, single header-only library `httplib.h`)
- **JSON Library:** `nlohmann/json` (v3.12.0, single header-only library `json.hpp`)
- **Socket Layer:** Windows Sockets 2 (`ws2_32.lib` / Winsock)
- **Data Interchange Format:** JSON (RESTful endpoints over HTTP)
- **Concurrency & Threading:** C++ Standard Library (`<mutex>`), thread pool embedded in `httplib`, and `std::mutex` synchronization for in-memory stock access
- **Development Environment:** Microsoft Visual Studio 2019 / MSVC (`MicroservicesDemo.sln`)
- **Testing & Client Tools:** Bruno, `curl`, Postman, or any HTTP REST client

---

## Overview

`MicroservicesDemo` is a C++ microservices demonstration showcasing:

- **Synchronous HTTP request/response communication** (`OrderService` -> `InventoryService`),
- **Thread-safe in-memory stock management** (`InventoryService` using a hardcoded initial stock value protected by `std::mutex`),
- **Resilient fault handling** (graceful HTTP `503`/`400` responses when dependencies are unreachable or reject orders).

---

## Project Structure

```text
MicroservicesDemo/
├── InventoryService/
│   ├── InventoryService.cpp
│   ├── InventoryService.vcxproj
│   ├── httplib.h
│   └── json.hpp
├── OrderService/
│   ├── OrderService.cpp
│   ├── OrderService.vcxproj
│   ├── httplib.h
│   └── json.hpp
├── MicroservicesDemo.sln
└── work.md
```

---

## Services Architecture

```text
Client (Bruno / cURL / REST Client)
   │
   │  POST /order  {"item": "...", "quantity": N}
   ▼
┌────────────────┐
│  OrderService  │
│  (Port 5002)   │
└───────┬────────┘
        │
        │  POST /reserve (Sync HTTP)
        ▼
┌────────────────┐
│InventoryService│  (In-memory hardcoded stock: 10)
│  (Port 5001)   │
└────────────────┘
```

### 1. InventoryService

- **Port:** `5001` (`0.0.0.0:5001`)
- **Storage:** In-memory hardcoded initial stock (`int stock = 10` for `"Mechanical Keyboard"`).
- **Thread Safety:** Uses `std::mutex stock_mutex` to synchronize reads and updates across `httplib` worker threads.
- **Endpoints:**
  - `GET /stock`: Returns current in-memory stock for `"Mechanical Keyboard"` as JSON.
    - **Sample Response (`200 OK`):**
      ```json
      {
          "item": "Mechanical Keyboard",
          "in_stock": true,
          "available_quantity": 10
      }
      ```
  - `POST /reserve`: Accepts JSON `{"item": "...", "quantity": N}` (`item` defaults to `"Mechanical Keyboard"` if omitted; `quantity` is required). Checks available stock and deducts the requested quantity in memory.
    - **Success (`200 OK`):**
      ```json
      {
          "reserved": true,
          "remaining_stock": 8
      }
      ```
    - **Insufficient Stock (`400 Bad Request`):**
      ```json
      {
          "reserved": false,
          "error": "Not enough stock",
          "available_quantity": 1
      }
      ```
    - **Invalid JSON / Missing Fields (`400 Bad Request`):** Returns `{"error": "..."}`.

### 2. OrderService

- **Port:** `5002` (`0.0.0.0:5002`)
- **Endpoints:**
  - `POST /order`: Orchestrates order creation by synchronously reserving stock with `InventoryService`.
  - **Workflow:**
    1. Parses incoming JSON body (`item` defaults to `"Unknown Item"`; `quantity` is required).
    2. Synchronously sends `POST http://localhost:5001/reserve` to `InventoryService` with `{"item": item, "quantity": qty}`.
    3. **Fault Handling (`503 Service Unavailable`):** If `InventoryService` is unreachable, returns `{"error": "InventoryService unreachable"}`.
    4. **Order Confirmed (`200 OK`):** When `InventoryService` returns `200` with `"reserved": true`, returns the confirmation JSON:
       ```json
       {
           "status": "CONFIRMED",
           "item": "Mechanical Keyboard",
           "quantity_ordered": 2,
           "warehouse_remaining": 8
       }
       ```
    5. **Order Rejected (`400 Bad Request`):** If stock reservation fails, returns `{"status": "REJECTED", "reason": "..."}`.
    6. **Invalid Request (`400 Bad Request`):** On JSON parse/type errors, returns `{"error": "..."}`.

---

## Dependencies

- **`httplib.h`**: Single-header C++ HTTP/HTTPS library (`cpp-httplib v0.69.0`) — used by `InventoryService` and `OrderService`.
- **`json.hpp`**: Single-header JSON for Modern C++ library (`nlohmann/json v3.12.0`) — used by `InventoryService` and `OrderService`.
- **Win32 API & Winsock (`ws2_32.lib`)**: Used for HTTP sockets.

---

## Running & Testing

1. **Build the Solution:**
   - Open `MicroservicesDemo.sln` in Visual Studio and build both projects (`InventoryService`, `OrderService`).

2. **Start All Services:**
   - Launch `InventoryService.exe` (listens on port `5001`).
   - Launch `OrderService.exe` (listens on port `5002`).

3. **Check Current Stock:**
   ```bash
   curl http://localhost:5001/stock
   ```

4. **Place an Order (Test Sync Reserve):**
   - Send a `POST` request using Bruno, Postman, or `curl`:
     ```bash
     curl -X POST http://localhost:5002/order -H "Content-Type: application/json" -d "{\"item\":\"Mechanical Keyboard\",\"quantity\":1}"
     ```
   - Observe that `OrderService` returns `200 OK` (`CONFIRMED`) and `InventoryService` deducts the quantity in memory.

5. **Test Edge Cases & Fault Tolerance:**
   - **Insufficient Stock:** Order more units than `available_quantity` to observe the `400 Bad Request` (`REJECTED`) response.
   - **InventoryService Offline:** Stop `InventoryService` and send `POST /order` to observe `503 Service Unavailable`.

---

## Test Payloads

### 1. Check Stock (`InventoryService`)
- **Method & URL:** `GET http://localhost:5001/stock`
- **cURL:**
  ```bash
  curl http://localhost:5001/stock
  ```
- **Expected Response (`200 OK`):**
  ```json
  {
      "item": "Mechanical Keyboard",
      "in_stock": true,
      "available_quantity": 10
  }
  ```

### 2. Reserve Stock Directly (`InventoryService`)
- **Method & URL:** `POST http://localhost:5001/reserve`
- **Headers:** `Content-Type: application/json`
- **Request Body:**
  ```json
  {
      "item": "Mechanical Keyboard",
      "quantity": 2
  }
  ```
- **cURL:**
  ```bash
  curl -X POST http://localhost:5001/reserve -H "Content-Type: application/json" -d "{\"item\":\"Mechanical Keyboard\",\"quantity\":2}"
  ```
- **Expected Response (`200 OK`):**
  ```json
  {
      "reserved": true,
      "remaining_stock": 8
  }
  ```

### 3. Place Valid Order (`OrderService` -> `InventoryService`)
- **Method & URL:** `POST http://localhost:5002/order`
- **Headers:** `Content-Type: application/json`
- **Request Body:**
  ```json
  {
      "item": "Mechanical Keyboard",
      "quantity": 2
  }
  ```
- **cURL:**
  ```bash
  curl -X POST http://localhost:5002/order -H "Content-Type: application/json" -d "{\"item\":\"Mechanical Keyboard\",\"quantity\":2}"
  ```
- **Expected Response (`200 OK`):**
  ```json
  {
      "status": "CONFIRMED",
      "item": "Mechanical Keyboard",
      "quantity_ordered": 2,
      "warehouse_remaining": 8
  }
  ```

### 4. Place Order with Insufficient Stock (`400 Bad Request`)
- **Method & URL:** `POST http://localhost:5002/order`
- **Headers:** `Content-Type: application/json`
- **Request Body:**
  ```json
  {
      "item": "Mechanical Keyboard",
      "quantity": 99
  }
  ```
- **cURL:**
  ```bash
  curl -X POST http://localhost:5002/order -H "Content-Type: application/json" -d "{\"item\":\"Mechanical Keyboard\",\"quantity\":99}"
  ```
- **Expected Response (`400 Bad Request`):**
  ```json
  {
      "status": "REJECTED",
      "reason": "Not enough stock"
  }
  ```

### 5. Invalid JSON / Missing `quantity` Field (`400 Bad Request`)
- **Method & URL:** `POST http://localhost:5002/order`
- **Headers:** `Content-Type: application/json`
- **Request Body:**
  ```json
  {
      "item": "Mechanical Keyboard"
  }
  ```
- **Expected Response (`400 Bad Request`):**
  ```json
  {
      "error": "[json.exception.out_of_range.403] key 'quantity' not found"
  }
  ```

### 6. `InventoryService` Offline (`503 Service Unavailable`)
- **Precondition:** Stop `InventoryService.exe` while `OrderService.exe` is running.
- **Method & URL:** `POST http://localhost:5002/order`
- **Request Body:**
  ```json
  {
      "item": "Mechanical Keyboard",
      "quantity": 1
  }
  ```
- **Expected Response (`503 Service Unavailable`):**
  ```json
  {
      "error": "InventoryService unreachable"
  }
  ```

---

## Source Code

### 1. `InventoryService/InventoryService.cpp`

```cpp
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
    httplib::Server svr;
    std::mutex stock_mutex; // Protects in-memory stock across httplib worker threads
    int stock = 10;         // Hardcoded initial stock for "Mechanical Keyboard"

    // 1. GET /stock -> Return current in-memory stock
    svr.Get("/stock", [&](const httplib::Request& req, httplib::Response& res)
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
    svr.Post("/reserve", [&](const httplib::Request& req, httplib::Response& res)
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
    svr.listen("0.0.0.0", 5001);
    return 0;
}
```

### 2. `OrderService/OrderService.cpp`

```cpp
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
```
