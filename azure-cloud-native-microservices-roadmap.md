# Azure Cloud-Native Microservices Roadmap (C++17 Baseline)

## Overview

You have already completed **Stage 1** (local synchronous REST communication between `OrderService` and `InventoryService`). Moving from local Windows prototypes to a production-ready **Azure cloud-native** architecture requires six additional stages:

1. **Externalizing configuration & adding health/timeout readiness**
2. **Adding persistent database storage**
3. **Packaging into cross-platform Linux containers**
4. **Deploying and exposing on Azure Container Apps**
5. **Adding asynchronous event-driven messaging & Saga compensation**
6. **Implementing observability and CI/CD automation**

Right now, `OrderService` and `InventoryService` are **stateful, hardcoded, local Windows prototypes**. If either service restarts or scales to multiple instances in Azure, all in-memory orders and stock changes are lost, and `localhost:5001` breaks across separate containers.

---

## Baseline Reference Architecture (Completed: Stage 1)

| Service | Port | Endpoints | Current State & Dependencies |
| :--- | :--- | :--- | :--- |
| **InventoryService** | `5001` | `GET /stock` (`?item=`), `POST /reserve` | In-memory `std::unordered_map` guarded by `std::mutex`; `cpp-httplib` + `nlohmann::json` |
| **OrderService** | `5002` | `POST /order`, `GET /orders`, `GET /orders/:id` | In-memory `std::vector` guarded by `std::mutex`, `std::atomic<int>` ID counter; calls `InventoryService` synchronously over HTTP |

---

## Gap Analysis: What Is Missing for Azure Cloud-Native?

| Area | Current State in Code | What Is Missing for Azure Cloud-Native |
| :--- | :--- | :--- |
| **Configuration** | Hardcoded `"localhost"` and ports `5001`/`5002` | Environment variables (`INVENTORY_HOST`, `INVENTORY_PORT`, `PORT`) so services discover each other dynamically |
| **State & Data** | In-memory `std::vector` and `std::unordered_map` | Stateless services backed by an external database (**Azure Database for PostgreSQL**) |
| **Health Probes** | None | `GET /health` endpoints so Azure knows when a container is alive and ready for traffic |
| **Packaging** | Windows `.exe` built in Visual Studio | Cross-platform **Linux Docker containers** stored in **Azure Container Registry (ACR)** |
| **Communication** | Synchronous HTTP REST only + commented-out timeout | Active timeouts/retries, an **API Gateway**, and async messaging (**Azure Service Bus**) |
| **Observability** | Plain `std::cout` text logs | Structured JSON logs with correlation IDs sent to **Azure Monitor / Log Analytics** |

---

## Complete 6-Stage Azure Cloud-Native Roadmap

### Stage 2: Refactor for 12-Factor Cloud Readiness (C++ Code Changes)
Before touching Azure, make both C++ services stateless and configurable so they can run anywhere:

* **Read Environment Variables:** Replace `"localhost"` and `5001`/`5002` with `std::getenv("INVENTORY_HOST")`, `std::getenv("INVENTORY_PORT")`, and `std::getenv("PORT")` (falling back to your current defaults for local Visual Studio debugging).
* **Add Health Check Endpoints:** Add `GET /health` returning HTTP `200` (`{"status": "UP"}`) on both services. Azure uses this probe to auto-restart crashed containers and route traffic only to healthy instances.
* **Uncomment & Enforce Timeouts:** Enable `set_connection_timeout(2)` and `set_read_timeout(5)` in `OrderService` so a hung downstream call never freezes incoming server threads.
* **Graceful Shutdown:** Handle `SIGINT` and `SIGTERM` signals (`svr.stop()`) so Azure can drain in-flight HTTP requests before terminating a container during updates or scale-down events.

---

### Stage 3: Externalize State with Managed Databases
Containers are ephemeral—Azure can destroy, move, or recreate them at any time.

* **Database Choice:** Use **Azure Database for PostgreSQL Flexible Server** (or run a local PostgreSQL container during development).
* **Database-per-Service Pattern:** Give `OrderService` and `InventoryService` separate databases or schemas so they never share tables directly.
* **C++ Integration:** Use **`libpqxx`** (the official C++ client for PostgreSQL) to replace `order_history` and `inventory` maps with atomic SQL transactions (`BEGIN` ... `COMMIT`), ensuring two simultaneous orders cannot oversell the last unit of stock.

---

### Stage 4: Containerize with Docker & Azure Container Registry (ACR)
Azure cloud-native platforms run Linux containers rather than standalone Windows `.exe` binaries.

* **Cross-Platform Build:** Add a clean `CMakeLists.txt` alongside your Visual Studio solution so the exact same C++17 source code compiles on both Windows (MSVC) and Linux (GCC/Clang).
* **Multi-Stage `Dockerfile`:** Compile your C++ binaries inside an Ubuntu/Debian builder stage and copy only the compiled executable and runtime shared libraries into a minimal runtime image.
* **Local Orchestration:** Test `OrderService`, `InventoryService`, and `PostgreSQL` together on your PC using `docker-compose.yml` (where `INVENTORY_HOST=inventory-service` resolves via Docker's internal DNS).
* **Push to Azure:** Upload your versioned container images to **Azure Container Registry (ACR)**.

---

### Stage 5: Deploy & Expose on Azure Container Apps (ACA)
For learning cloud-native microservices without the heavy operational overhead of managing Kubernetes clusters, **Azure Container Apps (ACA)** is the standard starting point on Azure (you can graduate to **Azure Kubernetes Service (AKS)** later if you need low-level cluster control).

* **Internal vs. External Ingress:**
  * Set `InventoryService` ingress to **Internal only** (reachable inside the Azure environment via `http://inventory-service` with zero public exposure).
  * Set `OrderService` (or an API Gateway) ingress to **External** (HTTPS).
* **API Gateway:** Place **Azure API Management (APIM)** (Consumption tier) or an NGINX/Envoy container in front of your services to handle TLS termination, rate limiting, and path routing (`/api/orders` -> `OrderService`).
* **Secrets Management:** Store database connection strings and passwords in **Azure Key Vault** and inject them securely as environment variables into your Container Apps.

---

### Stage 6: Add Async Event-Driven Communication & Saga Compensation
As you expand your system with additional microservices (such as `PaymentService` and `NotificationService`), long synchronous REST chains become fragile.

* **Asynchronous Messaging:** Introduce **Azure Service Bus** (or RabbitMQ locally). When `OrderService` confirms an order, it publishes an `OrderConfirmed` event to a Service Bus topic instead of waiting synchronously for `NotificationService` to send an email.
* **Saga Pattern (Compensating Transactions):** If `OrderService` reserves stock in `InventoryService` (`POST /reserve`) and a subsequent payment step fails, `OrderService` must call a compensating endpoint (`POST /release`) or publish an `OrderCancelled` event to restore the reserved stock.

---

### Stage 7: Production Observability & CI/CD Automation
* **Structured Logging & Distributed Tracing:** Replace plain `std::cout` lines with single-line JSON logs containing an `X-Correlation-ID` header propagated from `OrderService` to `InventoryService`. Azure Container Apps automatically streams `stdout` JSON logs into **Azure Log Analytics** so you can trace a single request across all microservices.
* **Autoscaling Rules:** Configure **KEDA** rules in Azure Container Apps to scale `OrderService` from `1` to `5` replicas automatically based on HTTP request concurrency or Service Bus queue depth.
* **CI/CD Pipeline:** Set up **GitHub Actions** or **Azure DevOps** pipelines to automatically build, test, push images to ACR, and deploy revisions to Azure Container Apps on every push.

---

## Recommended Next Step

Start with **Stage 2** right inside your existing Visual Studio project: update `OrderService.cpp` and `InventoryService.cpp` to read environment variables, expose `GET /health`, and enforce `cpp-httplib` client timeouts. This takes less than 30 minutes and prepares your code for both Docker and Azure.
