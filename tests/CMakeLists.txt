find_package(GTest REQUIRED)

add_library(cinema_core STATIC
    ../server/db.cpp
    ../server/logic.cpp
)
target_include_directories(cinema_core PUBLIC ../server ../common)
target_link_libraries(cinema_core PUBLIC SQLite::SQLite3 Threads::Threads)

add_executable(unit_tests
    test_db.cpp
    test_logic.cpp
)
target_link_libraries(unit_tests PRIVATE cinema_core GTest::gtest GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(unit_tests)
