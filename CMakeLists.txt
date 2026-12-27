cmake_minimum_required(VERSION 3.16)
project(MicroservicesDemo LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PostgreSQL REQUIRED)
find_package(Threads REQUIRED)

# InventoryService
add_executable(InventoryService
    InventoryService/InventoryService.cpp
)
target_include_directories(InventoryService PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/InventoryService
    ${PostgreSQL_INCLUDE_DIRS}
)
target_link_libraries(InventoryService PRIVATE
    ${PostgreSQL_LIBRARIES}
    Threads::Threads
)
if(WIN32)
    target_link_libraries(InventoryService PRIVATE ws2_32)
endif()

# OrderService
add_executable(OrderService
    OrderService/OrderService.cpp
)
target_include_directories(OrderService PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/OrderService
    ${PostgreSQL_INCLUDE_DIRS}
)
target_link_libraries(OrderService PRIVATE
    ${PostgreSQL_LIBRARIES}
    Threads::Threads
)
if(WIN32)
    target_link_libraries(OrderService PRIVATE ws2_32)
endif()
