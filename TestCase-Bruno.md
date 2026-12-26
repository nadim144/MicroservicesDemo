# Testing MicroservicesDemo with Bruno

This guide explains how to test both **InventoryService** (port `5001`, backed by PostgreSQL `inventory_db`) and **OrderService** (port `5002`, backed by PostgreSQL `orders_db`) using the Bruno collection located at:

`D:\Microservices\MicroservicesDemo\Bruno\MicroservicesDemo`

---

## 1. Prerequisites

1. **PostgreSQL** is running on `localhost:5432` with `inventory_db` (`products` table) and `orders_db` (`orders` table + `order_id_seq` sequence; `order_items` table is auto-created by `OrderService`).
2. **Start both services** (from Visual Studio or `x64\Debug\`):
   - `InventoryService.exe` → listening on `http://localhost:5001`
   - `OrderService.exe` → listening on `http://localhost:5002`
3. **Open Bruno:**
   - Click **Open Collection** and select `D:\Microservices\MicroservicesDemo\Bruno\MicroservicesDemo`.

> **Catalog Items (`inventory_db.products`):**
> `Gaming Mouse` (15), `USB-C Hub` (8), `Mechanical Keyboard` (8), `iPhone 16 Pro` (60), `Samsung Galaxy S24 Ultra` (75), `OnePlus 13` (85), `Google Pixel 9 Pro` (55), `Xiaomi 14 Ultra` (65), `Nothing Phone 2a` (90), `Vivo X100 Pro` (50), `MacBook Pro 16 M4` (55), `MacBook Air 15 M3` (70), `Dell XPS 15` (60), `Lenovo ThinkPad X1 Carbon` (80), `ASUS ROG Zephyrus G16` (50), `HP Spectre x360 14` (65), `Microsoft Surface Laptop 7` (75).

---

## 2. Health Checks (`GET /health`)

- **InventoryService Health:** `GET http://localhost:5001/health`
- **OrderService Health:** `GET http://localhost:5002/health`
- **Expected Status:** `200 OK`
- **Expected Response:**
  ```json
  {
      "database": "connected",
      "status": "UP"
  }
  ```

---

## 3. InventoryService Test Cases (`http://localhost:5001`)

### TC-1: Check Full Catalog (`Check_Current_Stock`)
- **Method & URL:** `GET http://localhost:5001/stock`
- **Expected Status:** `200 OK`
- **Expected Response:**
  ```json
  {
      "catalog": [
          {
              "available_quantity": 50,
              "in_stock": true,
              "item": "ASUS ROG Zephyrus G16"
          },
          ...
      ]
  }
  ```

### TC-2: Check Specific Item (`Specific Item`)
- **Method & URL:** `GET http://localhost:5001/stock?item=Gaming%20Mouse`
  *(In Bruno's **Params** tab, set key `item` = `Gaming Mouse`)*
- **Expected Status:** `200 OK`
- **Expected Response:**
  ```json
  {
      "available_quantity": 15,
      "in_stock": true,
      "item": "Gaming Mouse"
  }
  ```

### TC-3: Check Non-Existent Item (Negative Test)
- **Method & URL:** `GET http://localhost:5001/stock?item=Monitor`
- **Expected Status:** `404 Not Found`
- **Expected Response:**
  ```json
  {
      "error": "Item not found",
      "item": "Monitor"
  }
  ```

### TC-4: Reserve Single Item Directly (`Reserve_stock`)
- **Method & URL:** `POST http://localhost:5001/reserve`
- **Body (`JSON`):**
  ```json
  {
      "item": "USB-C Hub",
      "quantity": 2
  }
  ```
- **Expected Status:** `200 OK`
- **Expected Response:**
  ```json
  {
      "item": "USB-C Hub",
      "remaining_stock": 6,
      "reserved": true
  }
  ```

### TC-5: Reserve Multiple Items Atomically (`POST /reserve`)
- **Method & URL:** `POST http://localhost:5001/reserve`
- **Body (`JSON`):**
  ```json
  {
      "items": [
          { "item": "iPhone 16 Pro", "quantity": 2 },
          { "item": "MacBook Pro 16 M4", "quantity": 1 }
      ]
  }
  ```
- **Expected Status:** `200 OK`
- **Expected Response:**
  ```json
  {
      "items": [
          {
              "item": "MacBook Pro 16 M4",
              "quantity_reserved": 1,
              "remaining_stock": 54
          },
          {
              "item": "iPhone 16 Pro",
              "quantity_reserved": 2,
              "remaining_stock": 58
          }
      ],
      "reserved": true
  }
  ```

### TC-6: Reserve Validation & Atomic Rollback Cases (`POST /reserve`)
| Case | Request Body | Expected Status | Expected Response |
| :--- | :--- | :--- | :--- |
| **Zero / Negative Quantity** | `{"item": "USB-C Hub", "quantity": 0}` | `400 Bad Request` | `{"error": "Quantity must be greater than 0", "reserved": false}` |
| **Unknown Item** | `{"item": "Monitor", "quantity": 1}` | `404 Not Found` | `{"error": "Item does not exist in catalog", "item": "Monitor", "reserved": false}` |
| **Insufficient Stock** | `{"item": "USB-C Hub", "quantity": 999}` | `400 Bad Request` | `{"available_quantity": 6, "error": "Not enough stock", "item": "USB-C Hub", "reserved": false}` |
| **Batch Atomic Rollback** | `{"items": [{"item": "Gaming Mouse", "quantity": 1}, {"item": "USB-C Hub", "quantity": 999}]}` | `400 Bad Request` | `{"available_quantity": 6, "error": "Not enough stock", "item": "USB-C Hub", "reserved": false}` *(Gaming Mouse is NOT deducted)* |

---

## 4. OrderService Test Cases (`http://localhost:5002`)

### TC-7: Place a Single-Item Order (`Order`)
- **Method & URL:** `POST http://localhost:5002/order`
- **Body (`JSON`):**
  ```json
  {
      "item": "Mechanical Keyboard",
      "quantity": 2
  }
  ```
- **Expected Status:** `201 Created`
- **Expected Response:**
  ```json
  {
      "item": "Mechanical Keyboard",
      "order_id": "ORD-1001",
      "quantity_ordered": 2,
      "status": "CONFIRMED",
      "warehouse_remaining": 6
  }
  ```

### TC-8: Place a Multi-Item Order Together (`Order`)
- **Method & URL:** `POST http://localhost:5002/order`
- **Body (`JSON`):**
  ```json
  {
      "items": [
          {
              "item": "Mechanical Keyboard",
              "quantity": 1
          },
          {
              "item": "Gaming Mouse",
              "quantity": 2
          },
          {
              "item": "iPhone 16 Pro",
              "quantity": 1
          }
      ]
  }
  ```
- **Expected Status:** `201 Created`
- **Expected Response:**
  ```json
  {
      "items": [
          {
              "item": "Mechanical Keyboard",
              "quantity_ordered": 1,
              "warehouse_remaining": 5
          },
          {
              "item": "Gaming Mouse",
              "quantity_ordered": 2,
              "warehouse_remaining": 13
          },
          {
              "item": "iPhone 16 Pro",
              "quantity_ordered": 1,
              "warehouse_remaining": 59
          }
      ],
      "order_id": "ORD-1002",
      "status": "CONFIRMED",
      "total_quantity": 4
  }
  ```

### TC-9: Get All Confirmed Orders (`Orders`)
- **Method & URL:** `GET http://localhost:5002/orders`
- **Expected Status:** `200 OK`
- **Expected Response:**
  ```json
  {
      "orders": [
          {
              "item": "Mechanical Keyboard",
              "order_id": "ORD-1001",
              "quantity_ordered": 2,
              "status": "CONFIRMED"
          },
          {
              "item": "Mechanical Keyboard (x1), Gaming Mouse (x2), iPhone 16 Pro (x1)",
              "items": [
                  { "item": "Mechanical Keyboard", "quantity_ordered": 1 },
                  { "item": "Gaming Mouse", "quantity_ordered": 2 },
                  { "item": "iPhone 16 Pro", "quantity_ordered": 1 }
              ],
              "order_id": "ORD-1002",
              "quantity_ordered": 4,
              "status": "CONFIRMED"
          }
      ],
      "total_orders": 2
  }
  ```

### TC-10: Get Specific Order by ID (`Specific Order`)
- **Method & URL:** `GET http://localhost:5002/orders/ORD-1002`
- **Expected Status:** `200 OK`
- **Expected Response:**
  ```json
  {
      "item": "Mechanical Keyboard (x1), Gaming Mouse (x2), iPhone 16 Pro (x1)",
      "items": [
          { "item": "Mechanical Keyboard", "quantity_ordered": 1 },
          { "item": "Gaming Mouse", "quantity_ordered": 2 },
          { "item": "iPhone 16 Pro", "quantity_ordered": 1 }
      ],
      "order_id": "ORD-1002",
      "quantity_ordered": 4,
      "status": "CONFIRMED"
  }
  ```

### TC-11: Get Non-Existent Order ID (Negative Test)
- **Method & URL:** `GET http://localhost:5002/orders/ORD-9999`
- **Expected Status:** `404 Not Found`
- **Expected Response:**
  ```json
  {
      "error": "Order not found",
      "order_id": "ORD-9999"
  }
  ```

### TC-12: Order Validation, Atomic Rollback & Fault Tolerance (`POST /order`)
| Case | Precondition / Request Body | Expected Status | Expected Response |
| :--- | :--- | :--- | :--- |
| **Zero / Negative Quantity** | `{"item": "Mechanical Keyboard", "quantity": -1}` | `400 Bad Request` | `{"reason": "Quantity must be greater than 0", "status": "REJECTED"}` |
| **Empty `items` Array** | `{"items": []}` | `400 Bad Request` | `{"reason": "'items' must be a non-empty array", "status": "REJECTED"}` |
| **Insufficient Stock (Batch)** | `{"items": [{"item": "Gaming Mouse", "quantity": 1}, {"item": "USB-C Hub", "quantity": 999}]}` | `400 Bad Request` | `{"item": "USB-C Hub", "reason": "Not enough stock", "status": "REJECTED"}` *(no stock deducted for Gaming Mouse)* |
| **Unknown Item** | `{"item": "Monitor", "quantity": 1}` | `400 Bad Request` | `{"item": "Monitor", "reason": "Item does not exist in catalog", "status": "REJECTED"}` |
| **Missing `quantity` Field** | `{"item": "Mechanical Keyboard"}` | `400 Bad Request` | `{"error": "[json.exception.out_of_range.403] key 'quantity' not found"}` |
| **`InventoryService` Offline** | Stop `InventoryService.exe`, send any valid `POST /order` | `503 Service Unavailable` | `{"error": "InventoryService unreachable"}` |

---

## 5. Graceful Shutdown Test Case (`SIGINT` / `SIGTERM`)

### TC-13: Drain & Clean Exit on Shutdown Signal
1. Start both `InventoryService.exe` and `OrderService.exe` from separate terminal windows (e.g., `d:\Microservices\MicroservicesDemo\x64\Debug\`).
2. Confirm both are healthy in Bruno (`GET http://localhost:5001/health` and `GET http://localhost:5002/health` return `200 OK`).
3. In the `InventoryService.exe` terminal, press **`Ctrl + C`** (sends `SIGINT` / `CTRL_C_EVENT`).
4. **Expected Console Output (`InventoryService.exe`):**
   ```text
   [InventoryService] Shutdown signal received. Draining in-flight requests...
   [InventoryService] Shutdown complete.
   ```
   *(The process exits cleanly with code `0` instead of terminating abruptly.)*
5. **Verify in Bruno:**
   - `GET http://localhost:5001/health` → connection refused (port `5001` closed cleanly).
   - `POST http://localhost:5002/order` with `{"item": "Mechanical Keyboard", "quantity": 1}` → **`503 Service Unavailable`**:
     ```json
     {
         "error": "InventoryService unreachable"
     }
     ```
6. Press **`Ctrl + C`** in the `OrderService.exe` terminal and confirm:
   ```text
   [OrderService] Shutdown signal received. Draining in-flight requests...
   [OrderService] Shutdown complete.
   ```

---

## 6. Recommended End-to-End Flow in Bruno

1. Run **`GET /health`** on both `5001` and `5002` to confirm PostgreSQL is connected.
2. Run **InventoryService → `Check_Current_Stock`** to view all 17 catalog items.
3. Run **OrderService → `Order`** with a multi-item `"items"` body → confirm `201 Created` and `order_id`.
4. Run **InventoryService → `Specific Item`** (`?item=Gaming%20Mouse`) → verify stock was deducted.
5. Run **OrderService → `Orders`** and **`Specific Order`** → verify the `"items"` array is persisted in `orders_db`.
6. Run the **Batch Atomic Rollback** test (`Gaming Mouse: 1` + `USB-C Hub: 999`) → verify `400 Bad Request` and confirm `Gaming Mouse` stock did **not** change.
7. Run **TC-13 (Graceful Shutdown)** with `Ctrl + C` and verify `503 Service Unavailable` from `OrderService` once `InventoryService` stops.
