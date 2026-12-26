#include <gtest/gtest.h>

#include <boost/asio.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>

#include "csv_logger.hpp"
#include "order_book.hpp"
#include "tcp_server.hpp"

class TCPServerIntegrationTest : public ::testing::Test
{
protected:
    using tcp = boost::asio::ip::tcp;

    void SetUp() override
    {
        if (std::filesystem::exists(log_file_))
            std::filesystem::remove(log_file_);

        logger_ = std::make_unique<CSVLogger>(log_file_);
        book_ = std::make_unique<OrderBook>(*logger_);

        server_ = std::make_unique<net::TCPServer>(
            io_context_,
            tcp::endpoint(boost::asio::ip::address_v4::loopback(), 0),
            *book_);
        server_->run();
        server_thread_ = std::thread([this] { io_context_.run(); });

        socket_.connect(tcp::endpoint(boost::asio::ip::address_v4::loopback(),
                                       server_->local_port()));
    }

    void TearDown() override
    {
        boost::system::error_code ignored;
        socket_.shutdown(tcp::socket::shutdown_both, ignored);
        socket_.close(ignored);

        io_context_.stop();
        if (server_thread_.joinable())
            server_thread_.join();

        server_.reset();
        book_.reset();
        logger_.reset();

        if (std::filesystem::exists(log_file_))
            std::filesystem::remove(log_file_);
    }

    void send(const std::string &commands)
    {
        boost::asio::write(socket_, boost::asio::buffer(commands));
    }

    std::string read_until(const std::string &delimiter)
    {
        boost::asio::read_until(socket_, response_buffer_, delimiter);
        std::istream response_stream(&response_buffer_);
        std::string response;
        std::getline(response_stream, response, delimiter.back());
        return response;
    }

    std::string read_line()
    {
        boost::asio::read_until(socket_, response_buffer_, "\n");
        std::istream response_stream(&response_buffer_);
        std::string response;
        std::getline(response_stream, response);
        return response;
    }

    std::string read_trade_response()
    {
        boost::asio::read_until(socket_, response_buffer_, "--- End of List ---\n");
        std::istream response_stream(&response_buffer_);
        std::string response;
        std::getline(response_stream, response, '\0');
        return response;
    }

    const std::string log_file_ = "test_tcp_server_integration.csv";
    boost::asio::io_context io_context_;
    std::unique_ptr<CSVLogger> logger_;
    std::unique_ptr<OrderBook> book_;
    std::unique_ptr<net::TCPServer> server_;
    std::thread server_thread_;
    tcp::socket socket_{io_context_};
    boost::asio::streambuf response_buffer_;
};

TEST_F(TCPServerIntegrationTest, AcceptsOrdersCancelsAndReturnsSnapshots)
{
    send("ORDER buy 99 5 client-a\n");
    const std::string order_response = read_trade_response();
    EXPECT_NE(order_response.find("--- Trade List ---"), std::string::npos);

    send("SNAPSHOT 5\n");
    const std::string snapshot = read_line();
    EXPECT_NE(snapshot.find("\"bids\": [[99,5]]"), std::string::npos);

    send("CANCEL 1\n");
    EXPECT_EQ(read_line(), "CANCELLED");

    send("SNAPSHOT 5\n");
    const std::string empty_snapshot = read_line();
    EXPECT_NE(empty_snapshot.find("\"bids\": []"), std::string::npos);
}

TEST_F(TCPServerIntegrationTest, MatchesOrdersAndReturnsTradeDetails)
{
    send("ORDER sell 100 2 seller\n");
    read_trade_response();

    send("ORDER buy 100 2 buyer\n");
    const std::string trade_response = read_trade_response();

    EXPECT_NE(trade_response.find("Price: $100"), std::string::npos);
    EXPECT_NE(trade_response.find("Quantity: 2"), std::string::npos);
}

TEST_F(TCPServerIntegrationTest, RejectsMalformedCommandsAndKeepsConnectionAlive)
{
    send("\n"
         "ORDER buy nan 5 client-a\n"
         "ORDER buy 99 invalid client-a\n"
         "CANCEL -1\n"
         "SNAPSHOT invalid\n"
         "SNAPSHOT 5\n");

    EXPECT_EQ(read_line(), "ERROR empty command");
    EXPECT_EQ(read_line(), "ERROR Invalid price or quantity provided for ORDER command");
    EXPECT_EQ(read_line(), "ERROR Invalid price or quantity provided for ORDER command");
    EXPECT_EQ(read_line(), "ERROR invalid CANCEL arguments");
    EXPECT_EQ(read_line(), "ERROR invalid SNAPSHOT arguments");

    const std::string snapshot = read_line();
    EXPECT_NE(snapshot.find("\"bids\": []"), std::string::npos);
    EXPECT_NE(snapshot.find("\"asks\": []"), std::string::npos);
}
