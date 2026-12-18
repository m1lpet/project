cmake_minimum_required(VERSION 3.16)
project(cinema CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Threads REQUIRED)
find_package(SQLite3 REQUIRED)

add_executable(server server/server.cpp server/logic.cpp server/db.cpp)
target_link_libraries(server PRIVATE Threads::Threads SQLite::SQLite3)

add_executable(client client/client.cpp)
target_link_libraries(client PRIVATE Threads::Threads)

add_executable(test_logic tests/test_logic.cpp server/logic.cpp server/db.cpp)
target_link_libraries(test_logic PRIVATE Threads::Threads SQLite::SQLite3)

add_executable(test_protocol tests/test_protocol.cpp)
target_link_libraries(test_protocol PRIVATE Threads::Threads)