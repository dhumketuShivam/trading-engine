#include <gtest/gtest.h>
#include "engine/order_book.hpp"

using namespace engine;

static Order limit(OrderId id, Side side, Price price, Quantity qty) {
    return Order{.id = id, .side = side, .type = OrderType::Limit,
                 .price = price, .quantity = qty};
}

TEST(OrderBook, EmptyBookHasNoBestPrices) {
    OrderBook book;
    EXPECT_FALSE(book.best_bid().has_value());
    EXPECT_FALSE(book.best_ask().has_value());
    EXPECT_EQ(book.order_count(), 0u);
}

TEST(OrderBook, BestBidIsHighestPrice) {
    OrderBook book;
    book.add(limit(1, Side::Buy, 155000, 10));
    book.add(limit(2, Side::Buy, 155050, 10));
    book.add(limit(3, Side::Buy, 155025, 10));
    EXPECT_EQ(book.best_bid(), 155050);
}

TEST(OrderBook, BestAskIsLowestPrice) {
    OrderBook book;
    book.add(limit(1, Side::Sell, 155200, 10));
    book.add(limit(2, Side::Sell, 155100, 10));
    book.add(limit(3, Side::Sell, 155150, 10));
    EXPECT_EQ(book.best_ask(), 155100);
}

TEST(OrderBook, VolumeAddsUpAtSamePrice) {
    OrderBook book;
    book.add(limit(1, Side::Buy, 155000, 100));
    book.add(limit(2, Side::Buy, 155000, 50));
    EXPECT_EQ(book.volume_at(Side::Buy, 155000), 150u);
    EXPECT_EQ(book.order_count(), 2u);
}

TEST(OrderBook, CancelRemovesOrderAndEmptyLevel) {
    OrderBook book;
    book.add(limit(1, Side::Buy, 155050, 10));
    book.add(limit(2, Side::Buy, 155000, 10));
    EXPECT_TRUE(book.cancel(1));
    EXPECT_EQ(book.best_bid(), 155000);   // best moved down
    EXPECT_EQ(book.order_count(), 1u);
}

TEST(OrderBook, CancelUnknownIdReturnsFalse) {
    OrderBook book;
    EXPECT_FALSE(book.cancel(999));
}

TEST(OrderBook, DuplicateIdIsRejected) {
    OrderBook book;
    EXPECT_TRUE(book.add(limit(1, Side::Buy, 155000, 10)));
    EXPECT_FALSE(book.add(limit(1, Side::Sell, 156000, 5)));
    EXPECT_EQ(book.order_count(), 1u);
}