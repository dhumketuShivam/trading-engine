#include <gtest/gtest.h>
#include <vector>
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

// A listener that remembers every event the engine publishes.
struct Recorder {
    std::vector<Event> events;
    explicit Recorder(MatchingEngine& eng) {
        eng.events().subscribe([this](const Event& e) { events.push_back(e); });
    }
};

TEST(Events, NewOrderPublishesAccepted) {
    MatchingEngine eng;
    Recorder rec(eng);
    eng.submit(limit(1, Side::Buy, 155000, 10));
    ASSERT_EQ(rec.events.size(), 1u);
    ASSERT_TRUE(std::holds_alternative<OrderAccepted>(rec.events[0]));
    EXPECT_EQ(std::get<OrderAccepted>(rec.events[0]).order.id, 1u);
}

TEST(Events, MatchPublishesAcceptedThenTrade) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Sell, 155000, 10));
    Recorder rec(eng);   // start listening after the first order
    eng.submit(limit(2, Side::Buy, 155000, 10));
    ASSERT_EQ(rec.events.size(), 2u);
    EXPECT_TRUE(std::holds_alternative<OrderAccepted>(rec.events[0]));
    ASSERT_TRUE(std::holds_alternative<TradeExecuted>(rec.events[1]));
    const Trade& t = std::get<TradeExecuted>(rec.events[1]).trade;
    EXPECT_EQ(t.quantity, 10u);
    EXPECT_EQ(t.price, 155000);
}

TEST(Events, DuplicateIdPublishesRejected) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Buy, 155000, 10));
    Recorder rec(eng);
    eng.submit(limit(1, Side::Sell, 156000, 5));
    ASSERT_EQ(rec.events.size(), 1u);
    ASSERT_TRUE(std::holds_alternative<OrderRejected>(rec.events[0]));
    EXPECT_EQ(std::get<OrderRejected>(rec.events[0]).id, 1u);
}

TEST(Events, CancelPublishesOrderCancelled) {
    MatchingEngine eng;
    eng.submit(limit(1, Side::Buy, 155000, 10));
    Recorder rec(eng);
    EXPECT_TRUE(eng.cancel(1));
    ASSERT_EQ(rec.events.size(), 1u);
    ASSERT_TRUE(std::holds_alternative<OrderCancelled>(rec.events[0]));
    EXPECT_EQ(std::get<OrderCancelled>(rec.events[0]).id, 1u);
}

TEST(Events, CancelOfUnknownOrderPublishesNothing) {
    MatchingEngine eng;
    Recorder rec(eng);
    EXPECT_FALSE(eng.cancel(99));
    EXPECT_TRUE(rec.events.empty());
}

TEST(Events, EveryListenerIsNotified) {
    MatchingEngine eng;
    int first = 0;
    int second = 0;
    eng.events().subscribe([&first](const Event&) { ++first; });
    eng.events().subscribe([&second](const Event&) { ++second; });
    eng.submit(limit(1, Side::Buy, 155000, 10));
    EXPECT_EQ(first, 1);
    EXPECT_EQ(second, 1);
}

TEST(Events, UnfilledMarketOrderPublishesCancelled) {
    MatchingEngine eng;
    Recorder rec(eng);
    eng.submit(market(1, Side::Buy, 5));   // empty book, nothing to trade with
    ASSERT_EQ(rec.events.size(), 2u);
    EXPECT_TRUE(std::holds_alternative<OrderAccepted>(rec.events[0]));
    EXPECT_TRUE(std::holds_alternative<OrderCancelled>(rec.events[1]));
}