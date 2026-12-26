// tcp_server.cpp
#include "tcp_server.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cctype>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace net
{
    namespace
    {
        bool parse_unsigned(const std::string &text, uint64_t &value)
        {
            if (text.empty() || text.front() == '-')
                return false;

            const char *begin = text.data();
            const char *end = begin + text.size();
            const auto result = std::from_chars(begin, end, value);
            return result.ec == std::errc{} && result.ptr == end;
        }

        bool parse_price(const std::string &text, double &price)
        {
            try
            {
                std::size_t parsed = 0;
                price = std::stod(text, &parsed);
                return parsed == text.size() && std::isfinite(price) && price >= 0.0;
            }
            catch (const std::invalid_argument &)
            {
                return false;
            }
            catch (const std::out_of_range &)
            {
                return false;
            }
        }

        std::string uppercase(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(),
                           [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            return value;
        }

        std::string lowercase(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return value;
        }
    }

    TCPServer::TCPServer(boost::asio::io_context &ioc,
                         tcp::endpoint endpoint,
                         OrderBook &book)
        : ioc_(ioc),
          acceptor_(ioc, endpoint),
          book_(book)
    {
        std::cout << "[DEBUG] TCP server created" << std::endl;
    }

    void TCPServer::run()
    {
        do_accept();
    }

    unsigned short TCPServer::local_port() const
    {
        return acceptor_.local_endpoint().port();
    }

    void TCPServer::do_accept()
    {
        acceptor_.async_accept(
            [this](boost::system::error_code ec, tcp::socket socket)
            {
                if (!ec)
                {
                    auto session = std::make_shared<Session>(std::move(socket), book_);
                    session->start();
                }

                if (acceptor_.is_open())
                    do_accept();
            });
    }

    TCPServer::Session::Session(tcp::socket socket, OrderBook &book)
        : socket_(std::move(socket)),
          book_(book)
    {
    }

    void TCPServer::Session::start()
    {
        do_read();
    }

    void TCPServer::Session::do_read()
    {
        async_read_until(socket_, buffer_, "\n",
                         [self = shared_from_this()](boost::system::error_code ec, std::size_t bytes_transferred)
                         {
                             self->on_read(ec, bytes_transferred);
                         });
    }

    void TCPServer::Session::on_read(boost::system::error_code ec,
                                     std::size_t bytes_transferred)
    {
        if (ec)
        {
            if (ec != boost::asio::error::eof)
                std::cerr << "[ERROR] on_read: " << ec.message() << std::endl;

            boost::system::error_code ignored;
            socket_.close(ignored);
            return;
        }

        (void)bytes_transferred;
        std::istream is(&buffer_);
        std::string line;
        std::getline(is, line);
        process_line(line);
        do_read();
    }

    std::string formatTrades(const std::vector<Trade> &trades)
    {
        std::ostringstream oss;

        oss << "--- Trade List ---\n";
        for (size_t i = 0; i < trades.size(); ++i)
        {
            const auto &trade = trades[i];
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(trade.ts.time_since_epoch()).count();

            oss << "Trade " << i + 1 << ":\n";
            oss << "BuyOrder: " << trade.buy_order << "\n";
            oss << "SellOrder: " << trade.sell_order << "\n";
            oss << "Price: $" << trade.price << "\n";
            oss << "Quantity: " << trade.qty << "\n";
            oss << "Timestamp: " << ms << "\n";
        }
        oss << "--- End of List ---\n";
        return oss.str();
    }

    void TCPServer::Session::process_line(const std::string &line)
    {
        std::vector<std::string> tokens;
        std::istringstream iss(line);
        std::string token;
        while (iss >> token)
            tokens.push_back(token);

        if (tokens.empty())
        {
            write_response("ERROR empty command\n");
            return;
        }

        const std::string command = uppercase(tokens.front());

        if (command == "ORDER")
        {
            if (tokens.size() != 5)
            {
                write_response("ERROR Invalid ORDER arguments\n");
                return;
            }

            const std::string side_token = lowercase(tokens[1]);
            Side side;
            if (side_token == "buy")
                side = Side::Buy;
            else if (side_token == "sell")
                side = Side::Sell;
            else
            {
                write_response("ERROR Invalid side provided for ORDER command\n");
                return;
            }

            double price = 0.0;
            uint64_t qty = 0;
            if (!parse_price(tokens[2], price) || !parse_unsigned(tokens[3], qty) || qty == 0)
            {
                write_response("ERROR Invalid price or quantity provided for ORDER command\n");
                return;
            }

            ClientId clientId = tokens[4];
            Order ord(-1, clientId, side, price, qty, qty, std::chrono::system_clock::now());
            write_response(formatTrades(book_.place_order(ord)));
        }
        else if (command == "CANCEL")
        {
            uint64_t orderId = 0;
            if (tokens.size() != 2 || !parse_unsigned(tokens[1], orderId))
            {
                write_response("ERROR invalid CANCEL arguments\n");
                return;
            }

            const bool ok = book_.cancel_order(orderId);
            write_response(ok ? "CANCELLED\n" : "NOT_FOUND\n");
        }
        else if (command == "SNAPSHOT")
        {
            uint64_t depth = 0;
            if (tokens.size() != 2 || !parse_unsigned(tokens[1], depth) ||
                depth > static_cast<uint64_t>(std::numeric_limits<std::size_t>::max()))
            {
                write_response("ERROR invalid SNAPSHOT arguments\n");
                return;
            }

            write_response(book_.snapshot_top(static_cast<std::size_t>(depth)) + "\n");
        }
        else
        {
            write_response("ERROR unknown command\n");
        }
    }

    void TCPServer::Session::write_response(const std::string &resp)
    {
        const bool write_already_running = !write_queue_.empty();
        write_queue_.push_back(resp);
        if (!write_already_running)
            do_write();
    }

    void TCPServer::Session::do_write()
    {
        if (write_queue_.empty())
            return;

        boost::asio::async_write(
            socket_, boost::asio::buffer(write_queue_.front()),
            [self = shared_from_this()](boost::system::error_code ec, std::size_t)
            {
                if (ec)
                {
                    std::cerr << "[ERROR] Write failed: " << ec.message() << std::endl;
                    boost::system::error_code ignored;
                    self->socket_.close(ignored);
                    self->write_queue_.clear();
                    return;
                }

                self->write_queue_.pop_front();
                if (!self->write_queue_.empty())
                    self->do_write();
            });
    }

} // namespace net
