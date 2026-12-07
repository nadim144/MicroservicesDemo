# MicroservicesDemo

A lightweight C++ microservices demonstration built with Visual Studio 2019 (`v142`), `cpp-httplib`, and `nlohmann/json`, showcasing synchronous HTTP service-to-service communication and fault handling.

## Architecture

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

## Services

| Service | Port | Endpoints | Description |
| :--- | :--- | :--- | :--- |
| **InventoryService** | `5001` | `GET /stock`, `POST /reserve` | Manages thread-safe in-memory stock (`10` units of `"Mechanical Keyboard"`) |
| **OrderService** | `5002` | `POST /order` | Orchestrates order creation by reserving stock from `InventoryService` |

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
├── README.md
└── work.md
```

## Tech Stack

- **Language:** C++17 (MSVC `v142` toolset)
- **HTTP Library:** `cpp-httplib` (`v0.69.0`)
- **JSON Library:** `nlohmann/json` (`v3.12.0`)
- **Networking:** Windows Sockets 2 (`ws2_32.lib`)
- **Concurrency:** `std::mutex` for thread-safe in-memory stock updates

## Build & Run

1. Open `MicroservicesDemo.sln` in Visual Studio 2019 (or build with MSBuild for `Debug|x64`).
2. Start `InventoryService.exe` (listens on `http://localhost:5001`).
3. Start `OrderService.exe` (listens on `http://localhost:5002`).

## Quick Test Payloads

- **Check Stock (`GET http://localhost:5001/stock`):**
  ```bash
  curl http://localhost:5001/stock
  ```
- **Place Valid Order (`POST http://localhost:5002/order`):**
  ```bash
  curl -X POST http://localhost:5002/order -H "Content-Type: application/json" -d "{\"item\":\"Mechanical Keyboard\",\"quantity\":2}"
  ```
- **Insufficient Stock (`400 Bad Request`):**
  ```bash
  curl -X POST http://localhost:5002/order -H "Content-Type: application/json" -d "{\"item\":\"Mechanical Keyboard\",\"quantity\":99}"
  ```
- **Service Unavailable (`503 Service Unavailable`):** Stop `InventoryService.exe` and send `POST /order`.

For detailed endpoint specs, all test payloads, and full source listings, see [work.md](work.md).
