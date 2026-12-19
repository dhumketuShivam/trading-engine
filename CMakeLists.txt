cmake_minimum_required(VERSION 3.20)
project(TradingEngine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(engine src/version.cpp src/order_book.cpp src/matching_engine.cpp src/async_engine.cpp src/exchange.cpp src/trade_logger.cpp src/postgres_trade_writer.cpp)
target_include_directories(engine PUBLIC include)
target_compile_options(engine PRIVATE -Wall -Wextra -Wpedantic)
find_package(Threads REQUIRED)
target_link_libraries(engine PUBLIC Threads::Threads)

find_package(PkgConfig REQUIRED)
pkg_check_modules(PQ REQUIRED IMPORTED_TARGET libpq)
target_link_libraries(engine PRIVATE PkgConfig::PQ)

include(FetchContent)
FetchContent_Declare(googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.zip
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(googletest)

add_executable(demo apps/demo.cpp)
target_link_libraries(demo PRIVATE engine)
add_executable(simulator apps/simulator.cpp)
target_link_libraries(simulator PRIVATE engine)
add_executable(bench_matching benchmarks/bench_matching.cpp)
target_link_libraries(bench_matching PRIVATE engine)
enable_testing()
add_executable(engine_tests tests/test_sanity.cpp tests/test_order.cpp tests/test_order_book.cpp tests/test_matching_engine.cpp tests/test_events.cpp tests/test_async_engine.cpp tests/test_exchange.cpp tests/test_trade_logger.cpp tests/test_postgres.cpp)
target_link_libraries(engine_tests PRIVATE engine GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(engine_tests)