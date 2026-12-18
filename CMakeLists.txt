cmake_minimum_required(VERSION 3.16)
project(cinema CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SQLite3 REQUIRED)
find_package(Threads REQUIRED)

add_executable(cinema_server
    server/server.cpp
    server/db.cpp
    server/logic.cpp
)
target_include_directories(cinema_server PRIVATE server common)
target_link_libraries(cinema_server PRIVATE SQLite::SQLite3 Threads::Threads)

enable_testing()
add_subdirectory(tests)
