#include <gtest/gtest.h>
#include "engine/order.hpp"

using namespace engine;

static Order make_buy(Quantity qty) {
    return Order{.id = 1, .side = Side::Buy, .type = OrderType::Limit,
                 .price = 155025, .quantity = qty};
}

TEST(Order, NewOrderIsUnfilled) {
    Order o = make_buy(100);
    EXPECT_EQ(o.remaining(), 100u);
    EXPECT_FALSE(o.is_filled());
}

TEST(Order, PartialFillReducesRemaining) {
    Order o = make_buy(100);
    o.fill(30);
    EXPECT_EQ(o.filled, 30u);
    EXPECT_EQ(o.remaining(), 70u);
    EXPECT_FALSE(o.is_filled());
}

TEST(Order, FullFillMarksOrderFilled) {
    Order o = make_buy(100);
    o.fill(60);
    o.fill(40);
    EXPECT_EQ(o.remaining(), 0u);
    EXPECT_TRUE(o.is_filled());
}