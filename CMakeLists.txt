cmake_minimum_required(VERSION 3.16)
project(cinema CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SQLite3 REQUIRED)
find_package(Threads REQUIRED)
find_package(GTest REQUIRED)
find_package(Catch2 3 REQUIRED)

add_executable(cinema_server
    server/server.cpp
    server/db.cpp
    server/logic.cpp
)
target_include_directories(cinema_server PRIVATE server common)
target_link_libraries(cinema_server PRIVATE SQLite::SQLite3 Threads::Threads)

add_executable(cinema_client
    client/client.cpp
)
target_include_directories(cinema_client PRIVATE client common)
target_link_libraries(cinema_client PRIVATE Threads::Threads)

add_library(cinema_core STATIC
    server/db.cpp
    server/logic.cpp
)
target_include_directories(cinema_core PUBLIC server common)
target_link_libraries(cinema_core PUBLIC SQLite::SQLite3 Threads::Threads)


add_executable(unit_tests
    tests/test_db.cpp
    tests/test_logic.cpp
    tests/test_message.cpp
)
target_link_libraries(unit_tests PRIVATE cinema_core GTest::gtest GTest::gtest_main)


add_executable(integration_tests
    tests/test_integration.cpp
)
target_link_libraries(integration_tests PRIVATE cinema_core GTest::gtest GTest::gtest_main)

add_executable(test_protocol
    tests/test_protocol.cpp
)
target_include_directories(test_protocol PRIVATE common server)
target_link_libraries(test_protocol PRIVATE Catch2::Catch2WithMain Threads::Threads)

add_executable(client
    client/client.cpp
)
target_include_directories(client PRIVATE common server)
target_link_libraries(client PRIVATE Threads::Threads)

add_executable(test_client
    tests/test_client.cpp
)
target_include_directories(test_client PRIVATE common server)
target_link_libraries(test_client PRIVATE cinema_core GTest::gtest GTest::gtest_main)


add_executable(test_client
    tests/test_client.cpp
)
target_include_directories(test_client PRIVATE common server client)
target_link_libraries(test_client PRIVATE cinema_core Threads::Threads)

enable_testing()
include(GoogleTest)
gtest_discover_tests(unit_tests)
gtest_discover_tests(integration_tests)
