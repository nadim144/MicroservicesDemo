# Testing MicroservicesDemo with Bruno

This guide explains how to test both **InventoryService** (port `5001`) and **OrderService** (port `5002`) using the Bruno collection located at:

`D:\Microservices\MicroservicesDemo\Bruno\MicroservicesDemo`

---

## 1. Prerequisites

1. **Start both services** (from Visual Studio or `x64\Debug\`):
   - `InventoryService.exe` → listening on `http://localhost:5001`
   - `OrderService.exe` → listening on `http://localhost:5002`
2. **Open Bruno:**
   - Click **Open Collection** and select `D:\Microservices\MicroservicesDemo\Bruno\MicroservicesDemo`.
   - You will see two folders: **InventoryService** and **OrderService**.

> **Initial In-Memory Catalog (`InventoryService`):**
> - `Mechanical Keyboard`: `10`
> - `Gaming Mouse`: `15`
> - `USB-C Hub`: `8`

---

## 2. InventoryService Test Cases (`http://localhost:5001`)

### TC-1: Check Full Catalog (`Check_Current_Stock`)
- **Method & URL:** `GET http://localhost:5001/stock`
- **Expected Status:** `200 OK`
- **Expected Response:**
  ```json
  {
      "catalog": [
          {
              "available_quantity": 10,
              "in_stock": true,
              "item": "Mechanical Keyboard"
          },
          {
              "available_quantity": 15,
              "in_stock": true,
              "item": "Gaming Mouse"
          },
          {
              "available_quantity": 8,
              "in_stock": true,
              "item": "USB-C Hub"
          }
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

### TC-4: Reserve Stock Directly (`Reserve_stock`)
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

### TC-5: Reserve Stock Validation & Error Cases (`POST /reserve`)
| Case | Request Body | Expected Status | Expected Response |
| :--- | :--- | :--- | :--- |
| **Zero / Negative Quantity** | `{"item": "USB-C Hub", "quantity": 0}` | `400 Bad Request` | `{"error": "Quantity must be greater than 0", "reserved": false}` |
| **Unknown Item** | `{"item": "Monitor", "quantity": 1}` | `404 Not Found` | `{"error": "Item does not exist in catalog", "reserved": false}` |
| **Insufficient Stock** | `{"item": "USB-C Hub", "quantity": 99}` | `400 Bad Request` | `{"available_quantity": 6, "error": "Not enough stock", "reserved": false}` |

---

## 3. OrderService Test Cases (`http://localhost:5002`)

### TC-6: Place a Valid Order (`Order`)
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
      "warehouse_remaining": 8
  }
  ```
  *(Each confirmed order increments `order_id`: `ORD-1001`, `ORD-1002`, ...)*

### TC-7: Get All Confirmed Orders (`Orders`)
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
          }
      ],
      "total_orders": 1
  }
  ```

### TC-8: Get Specific Order by ID (`Specific Order`)
- **Method & URL:** `GET http://localhost:5002/orders/ORD-1001`
- **Expected Status:** `200 OK`
- **Expected Response:**
  ```json
  {
      "item": "Mechanical Keyboard",
      "order_id": "ORD-1001",
      "quantity_ordered": 2,
      "status": "CONFIRMED"
  }
  ```

### TC-9: Get Non-Existent Order ID (Negative Test)
- **Method & URL:** `GET http://localhost:5002/orders/ORD-9999`
- **Expected Status:** `404 Not Found`
- **Expected Response:**
  ```json
  {
      "error": "Order not found",
      "order_id": "ORD-9999"
  }
  ```

### TC-10: Order Validation & Fault Tolerance Cases (`POST /order`)
| Case | Precondition / Request Body | Expected Status | Expected Response |
| :--- | :--- | :--- | :--- |
| **Zero / Negative Quantity** | `{"item": "Mechanical Keyboard", "quantity": -1}` | `400 Bad Request` | `{"reason": "Quantity must be greater than 0", "status": "REJECTED"}` |
| **Insufficient Stock** | `{"item": "Mechanical Keyboard", "quantity": 99}` | `400 Bad Request` | `{"reason": "Not enough stock", "status": "REJECTED"}` |
| **Unknown Item** | `{"item": "Monitor", "quantity": 1}` | `400 Bad Request` | `{"reason": "Item does not exist in catalog", "status": "REJECTED"}` |
| **Missing `quantity` Field** | `{"item": "Mechanical Keyboard"}` | `400 Bad Request` | `{"error": "[json.exception.out_of_range.403] key 'quantity' not found"}` |
| **`InventoryService` Offline** | Stop `InventoryService.exe`, send `{"item": "Mechanical Keyboard", "quantity": 1}` | `503 Service Unavailable` | `{"error": "InventoryService unreachable"}` |

---

## 4. Recommended End-to-End Flow in Bruno

1. Run **InventoryService → `Check_Current_Stock`** to verify initial quantities (`10`, `15`, `8`).
2. Run **OrderService → `Order`** with `{"item": "Mechanical Keyboard", "quantity": 2}` → confirm `201 Created` and `order_id: "ORD-1001"`.
3. Run **InventoryService → `Specific Item`** (`?item=Mechanical%20Keyboard`) → verify `available_quantity` dropped to `8`.
4. Run **OrderService → `Orders`** → verify `total_orders: 1`.
5. Run **OrderService → `Specific Order`** (`/orders/ORD-1001`) → verify the saved order record.
6. Test negative cases (insufficient stock `400`, unknown order `404`, and stopping `InventoryService.exe` for `503`).
