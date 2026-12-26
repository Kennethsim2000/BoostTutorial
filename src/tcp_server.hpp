#pragma once

// Protocol (text):
//   ORDER <buy|sell> <price> <qty> <client>
//   CANCEL <order_id>
//   SNAPSHOT <depth>

#include <boost/asio.hpp>
#include <deque>
#include <memory>
#include <string>

#include "order_book.hpp"

namespace net
{
    using boost::asio::ip::tcp;

    class TCPServer : public std::enable_shared_from_this<TCPServer>
    {
    public:
        TCPServer(boost::asio::io_context &ioc, tcp::endpoint endpoint, OrderBook &book);

        // Start accepting connections
        void run();

    private:
        void do_accept();

        // Inner per-connection session
        struct Session : public std::enable_shared_from_this<Session>
        {
            Session(tcp::socket socket, OrderBook &book);
            void start();

        private:
            void do_read();
            void on_read(boost::system::error_code ec, std::size_t bytes_transferred);
            void process_line(const std::string &line);
            void write_response(const std::string &resp);
            void do_write();

            tcp::socket socket_;
            boost::asio::streambuf buffer_;
            OrderBook &book_;
            std::deque<std::string> write_queue_;
            bool write_in_progress_{false};
        };

        boost::asio::io_context &ioc_;
        tcp::acceptor acceptor_;
        OrderBook &book_;
    };

} // namespace net
