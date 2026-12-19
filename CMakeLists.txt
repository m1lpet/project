cmake_minimum_required(VERSION 3.16)
project(cinema CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SQLite3 REQUIRED)
find_package(Threads REQUIRED)
find_package(GTest REQUIRED)

# ---------- Сервер ----------
add_executable(cinema_server
    server/server.cpp
    server/db.cpp
    server/logic.cpp
)
target_include_directories(cinema_server PRIVATE server common)
target_link_libraries(cinema_server PRIVATE SQLite::SQLite3 Threads::Threads)

# ---------- Общая библиотека для тестов ----------
add_library(cinema_core STATIC
    server/db.cpp
    server/logic.cpp
)
target_include_directories(cinema_core PUBLIC server common)
target_link_libraries(cinema_core PUBLIC SQLite::SQLite3 Threads::Threads)

# ---------- Unit-тесты (GoogleTest) ----------
add_executable(unit_tests
    tests/test_db.cpp
    tests/test_logic.cpp
    tests/test_message.cpp
)
target_link_libraries(unit_tests PRIVATE cinema_core GTest::gtest GTest::gtest_main)

# ---------- Интеграционные тесты (GoogleTest) ----------
add_executable(integration_tests
    tests/test_integration.cpp
)
target_link_libraries(integration_tests PRIVATE cinema_core GTest::gtest GTest::gtest_main)

# ---------- Протокол (свой main) ----------
add_executable(test_protocol
    tests/test_protocol.cpp
)
target_include_directories(test_protocol PRIVATE common server)
target_link_libraries(test_protocol PRIVATE Threads::Threads)

# ---------- Клиент (свой main) ----------
add_executable(test_client
    tests/test_client.cpp
)
target_include_directories(test_client PRIVATE common server)
target_link_libraries(test_client PRIVATE cinema_core Threads::Threads)

# ---------- Регистрация тестов ----------
enable_testing()
include(GoogleTest)
gtest_discover_tests(unit_tests)
gtest_discover_tests(integration_tests)
