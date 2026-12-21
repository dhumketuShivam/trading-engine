#include <gtest/gtest.h>
#include "engine/matching_engine.hpp"

using namespace engine;

static Order limit(OrderId id, Side side, Price price, Quantity qty) {
    return Order{.id = id, .side = side, .type = OrderType::Limit,
                 .price = price, .quantity = qty};
}

static Order market(OrderId id, Side side, Quantity qty) {
    return Order{.id = id, .side = side, .type = OrderType::Market,
                 .quantity = qty};
}

TEST(MatchingEngine, LimitOrderRestsWhenNothingToMatch) {
    MatchingEngine eng;
    auto trades = eng.submit(limit(1, Side::Buy, 155000, 10));
    EXPECT_TRUE(trades.empty());
    EXPECT_EQ(eng.book().best_bid(), 155000);
}

TEST(MatchingEngine, ExactMatchTradesAndClearsBook) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Sell, 155000, 10));
    auto trades = eng.submit(limit(2, Side::Buy, 155000, 10));
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(trades[0].buy_order_id, 2u);
    EXPECT_EQ(trades[0].sell_order_id, 1u);
    EXPECT_EQ(trades[0].price, 155000);
    EXPECT_EQ(trades[0].quantity, 10u);
    EXPECT_EQ(eng.book().order_count(), 0u);
}

TEST(MatchingEngine, TradeHappensAtRestingOrderPrice) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Sell, 155000, 10));
    auto trades = eng.submit(limit(2, Side::Buy, 155500, 10));
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(trades[0].price, 155000);
}

TEST(MatchingEngine, PartialFillLeavesRestingRemainder) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Sell, 155000, 100));
    auto trades = eng.submit(limit(2, Side::Buy, 155000, 30));
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(trades[0].quantity, 30u);
    EXPECT_EQ(eng.book().volume_at(Side::Sell, 155000), 70u);
}

TEST(MatchingEngine, IncomingRemainderRestsInBook) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Sell, 155000, 40));
    auto trades = eng.submit(limit(2, Side::Buy, 155000, 100));
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(trades[0].quantity, 40u);
    EXPECT_EQ(eng.book().volume_at(Side::Buy, 155000), 60u);
}

TEST(MatchingEngine, EarlierOrderAtSamePriceMatchesFirst) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Sell, 155000, 10));
    eng.submit(limit(2, Side::Sell, 155000, 10));
    auto trades = eng.submit(limit(3, Side::Buy, 155000, 10));
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(trades[0].sell_order_id, 1u);
    EXPECT_EQ(eng.book().order_count(), 1u);   // order 2 still waiting
}

TEST(MatchingEngine, BetterPriceMatchesFirst) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Sell, 155100, 10));
    eng.submit(limit(2, Side::Sell, 155000, 10));
    auto trades = eng.submit(limit(3, Side::Buy, 155200, 10));
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(trades[0].sell_order_id, 2u);
    EXPECT_EQ(trades[0].price, 155000);
}

TEST(MatchingEngine, MarketOrderSweepsMultipleLevels) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Sell, 155000, 10));
    eng.submit(limit(2, Side::Sell, 155100, 10));
    auto trades = eng.submit(market(3, Side::Buy, 15));
    ASSERT_EQ(trades.size(), 2u);
    EXPECT_EQ(trades[0].price, 155000);
    EXPECT_EQ(trades[0].quantity, 10u);
    EXPECT_EQ(trades[1].price, 155100);
    EXPECT_EQ(trades[1].quantity, 5u);
    EXPECT_EQ(eng.book().volume_at(Side::Sell, 155100), 5u);
}

TEST(MatchingEngine, UnfilledMarketOrderIsDiscarded) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Sell, 155000, 10));
    auto trades = eng.submit(market(2, Side::Buy, 25));
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(trades[0].quantity, 10u);
    EXPECT_EQ(eng.book().order_count(), 0u);   // nothing rested
}

TEST(MatchingEngine, NonCrossingOrdersBothRest) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Sell, 155100, 10));
    auto trades = eng.submit(limit(2, Side::Buy, 155000, 10));
    EXPECT_TRUE(trades.empty());
    EXPECT_EQ(eng.book().best_bid(), 155000);
    EXPECT_EQ(eng.book().best_ask(), 155100);
}

TEST(MatchingEngine, IncomingSellMatchesRestingBid) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Buy, 155000, 10));
    auto trades = eng.submit(limit(2, Side::Sell, 154900, 10));
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(trades[0].buy_order_id, 1u);
    EXPECT_EQ(trades[0].sell_order_id, 2u);
    EXPECT_EQ(trades[0].price, 155000);
}

TEST(MatchingEngine, CancelRemovesRestingOrder) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Buy, 155000, 10));
    EXPECT_TRUE(eng.cancel(1));
    EXPECT_EQ(eng.book().order_count(), 0u);
}


TEST(MatchingEngine, SubmitCanReuseOneTradeBuffer) {
    MatchingEngine eng;
    std::vector<Trade> trades;
    eng.submit(limit(1, Side::Sell, 155000, 10), trades);
    EXPECT_TRUE(trades.empty());
    eng.submit(limit(2, Side::Buy, 155000, 10), trades);
    ASSERT_EQ(trades.size(), 1u);
    eng.submit(limit(3, Side::Buy, 154000, 10), trades);   // no match
    EXPECT_TRUE(trades.empty());                           // buffer was cleared
}