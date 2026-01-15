cmake_minimum_required(VERSION 3.10)
project(NSE_MarketData)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O3 -march=native -Wall -Wextra")

# Server executable
add_executable(exchange_simulator
    src/server/exchange_simulator.cpp
)

# Client executable
add_executable(feed_handler
    src/client/feed_handler.cpp
)

target_link_libraries(exchange_simulator pthread)
target_link_libraries(feed_handler pthread)
