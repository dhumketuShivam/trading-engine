#include <gtest/gtest.h>
#include <thread>
#include <variant>
#include <vector>
#include "engine/async_engine.hpp"

using namespace engine;

static Order limit(OrderId id, Side side, Price price, Quantity qty) {
    return Order{.id = id, .side = side, .type = OrderType::Limit,
                 .price = price, .quantity = qty};
}

TEST(AsyncEngine, OrdersFromOneThreadAreMatched) {
    AsyncEngine eng;
    int trades = 0;
    eng.events().subscribe([&trades](const Event& e) {
        if (std::holds_alternative<TradeExecuted>(e)) ++trades;
    });
    eng.start();
    eng.submit(limit(1, Side::Sell, 155000, 10));
    eng.submit(limit(2, Side::Buy, 155000, 10));
    eng.stop();
    EXPECT_EQ(trades, 1);
    EXPECT_EQ(eng.book().order_count(), 0u);
}

TEST(AsyncEngine, StopProcessesEverythingAlreadyQueued) {
    AsyncEngine eng;
    eng.start();
    for (OrderId id = 1; id <= 100; ++id) {
        eng.submit(limit(id, Side::Buy, 155000, 1));
    }
    eng.stop();
    EXPECT_EQ(eng.book().order_count(), 100u);
}

TEST(AsyncEngine, CancelIsProcessedInOrderAfterSubmit) {
    AsyncEngine eng;
    eng.start();
    eng.submit(limit(1, Side::Buy, 155000, 10));
    eng.cancel(1);
    eng.stop();
    EXPECT_EQ(eng.book().order_count(), 0u);
}

TEST(AsyncEngine, ManyThreadsSubmitAtTheSameTime) {
    constexpr int kThreads = 4;
    constexpr int kOrdersPerThread = 1000;

    AsyncEngine eng;
    int trades = 0;
    eng.events().subscribe([&trades](const Event& e) {
        if (std::holds_alternative<TradeExecuted>(e)) ++trades;
    });
    eng.start();

    std::vector<std::thread> clients;
    for (int t = 0; t < kThreads; ++t) {
        clients.emplace_back([&eng, t] {
            for (int i = 0; i < kOrdersPerThread; ++i) {
                const OrderId id = static_cast<OrderId>(t) * kOrdersPerThread + i + 1;
                const Side side = (i % 2 == 0) ? Side::Buy : Side::Sell;
                eng.submit(limit(id, side, 155000, 1));
            }
        });
    }
    for (std::thread& client : clients) client.join();
    eng.stop();

    // Exactly half of all orders are buys and half are sells, all at one
    // price and size, so however they interleave everything must pair up.
    EXPECT_EQ(trades, kThreads * kOrdersPerThread / 2);
    EXPECT_EQ(eng.book().order_count(), 0u);
}