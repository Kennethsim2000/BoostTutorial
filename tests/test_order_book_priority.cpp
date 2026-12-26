#include <gtest/gtest.h>

#include "csv_logger.hpp"
#include "order_book.hpp"
#include "test_helpers.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

class OrderBookPriorityTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (std::filesystem::exists(test_filename_))
        {
            std::filesystem::remove(test_filename_);
        }

        logger_ = std::make_unique<CSVLogger>(test_filename_);
        book_ = std::make_unique<OrderBook>(*logger_);
    }

    void TearDown() override
    {
        book_.reset();
        logger_.reset();

        if (std::filesystem::exists(test_filename_))
        {
            std::filesystem::remove(test_filename_);
        }
    }

    const std::string test_filename_ = "test_trades_priority.csv";
    std::unique_ptr<CSVLogger> logger_;
    std::unique_ptr<OrderBook> book_;
};

TEST_F(OrderBookPriorityTest, BuyMatchesLowestAskFirstThenUsesTimePriority)
{
    book_->place_order(createSellOrder(101.0, 5));
    book_->place_order(createSellOrder(100.0, 3));
    book_->place_order(createSellOrder(100.0, 4));

    const auto trades = book_->place_order(createBuyOrder(101.0, 10));

    ASSERT_EQ(trades.size(), 3);
    verifyTrade(trades[0], 4, 2, 100.0, 3);
    verifyTrade(trades[1], 4, 3, 100.0, 4);
    verifyTrade(trades[2], 4, 1, 101.0, 3);

    ASSERT_TRUE(book_->best_ask().has_value());
    EXPECT_DOUBLE_EQ(*book_->best_ask(), 101.0);
    EXPECT_EQ(book_->get_qty(101.0, Side::Sell), 2);
}

TEST_F(OrderBookPriorityTest, SellMatchesHighestBidFirstThenUsesTimePriority)
{
    book_->place_order(createBuyOrder(99.0, 2));
    book_->place_order(createBuyOrder(100.0, 3));
    book_->place_order(createBuyOrder(100.0, 4));

    const auto trades = book_->place_order(createSellOrder(99.0, 8));

    ASSERT_EQ(trades.size(), 3);
    verifyTrade(trades[0], 2, 4, 100.0, 3);
    verifyTrade(trades[1], 3, 4, 100.0, 4);
    verifyTrade(trades[2], 1, 4, 99.0, 1);

    ASSERT_TRUE(book_->best_bid().has_value());
    EXPECT_DOUBLE_EQ(*book_->best_bid(), 99.0);
    EXPECT_EQ(book_->get_qty(99.0, Side::Buy), 1);
}

TEST_F(OrderBookPriorityTest, IncomingRemainderRestsOnBookAfterPartialExecution)
{
    book_->place_order(createSellOrder(100.0, 3));

    const auto trades = book_->place_order(createBuyOrder(101.0, 5));

    ASSERT_EQ(trades.size(), 1);
    verifyTrade(trades[0], 2, 1, 100.0, 3);

    ASSERT_TRUE(book_->best_bid().has_value());
    EXPECT_DOUBLE_EQ(*book_->best_bid(), 101.0);
    EXPECT_EQ(book_->get_qty(101.0, Side::Buy), 2);
    EXPECT_FALSE(book_->best_ask().has_value());
}

TEST_F(OrderBookPriorityTest, RestingRemainderStaysAvailableAfterPartialExecution)
{
    book_->place_order(createSellOrder(100.0, 5));

    const auto first_trades = book_->place_order(createBuyOrder(100.0, 2));

    ASSERT_EQ(first_trades.size(), 1);
    verifyTrade(first_trades[0], 2, 1, 100.0, 2);
    EXPECT_EQ(book_->get_qty(100.0, Side::Sell), 3);

    const auto second_trades = book_->place_order(createBuyOrder(100.0, 3));

    ASSERT_EQ(second_trades.size(), 1);
    verifyTrade(second_trades[0], 3, 1, 100.0, 3);
    EXPECT_FALSE(book_->best_ask().has_value());
}

TEST_F(OrderBookPriorityTest, NonCrossingOrdersRemainOnTheirRespectiveSides)
{
    EXPECT_TRUE(book_->place_order(createBuyOrder(100.0, 7)).empty());
    EXPECT_TRUE(book_->place_order(createSellOrder(101.0, 9)).empty());

    ASSERT_TRUE(book_->best_bid().has_value());
    ASSERT_TRUE(book_->best_ask().has_value());
    EXPECT_DOUBLE_EQ(*book_->best_bid(), 100.0);
    EXPECT_DOUBLE_EQ(*book_->best_ask(), 101.0);
    EXPECT_EQ(book_->get_qty(100.0, Side::Buy), 7);
    EXPECT_EQ(book_->get_qty(101.0, Side::Sell), 9);
}
