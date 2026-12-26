find_package(GTest REQUIRED) # tell CMAKE to find googleTest, add its include directories, link against it

# Basic test
add_executable(test_basic test_order_book_basic.cpp test_order_book_priority.cpp test_csv_logger.cpp test_order_book_cancel.cpp test_performance.cpp test_helpers.cpp test_integration.cpp)
target_link_libraries(test_basic
    PRIVATE
    trader_core
    GTest::gtest
    GTest::gtest_main
)

# TCP client/server integration tests
add_executable(test_tcp_server test_tcp_server.cpp)
target_link_libraries(test_tcp_server
    PRIVATE
    trader_core
    GTest::gtest
    GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(test_basic)
gtest_discover_tests(test_tcp_server)
