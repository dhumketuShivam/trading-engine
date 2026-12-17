#include <gtest/gtest.h>
#include <atomic>
#include <string>
#include <thread>
#include <variant>
#include <vector>
#include "engine/exchange.hpp"

using namespace engine;

static Order limit(OrderId id, Side side, Price price, Quantity qty) {
    return Order{.id = id, .side = side, .type = OrderType::Limit,
                 .price = price, .quantity = qty};
}

static std::vector<std::string> names(std::vector<std::string> v) { return v; }

TEST(Exchange, UnknownSymbolIsRejected) {
    Exchange ex(names({"INFY"}));
    EXPECT_FALSE(ex.submit("TCS", limit(1, Side::Buy, 155000, 10)));
    EXPECT_FALSE(ex.cancel("TCS", 1));
    EXPECT_EQ(ex.book("TCS"), nullptr);
}

TEST(Exchange, SymbolsAreIndependent) {
    Exchange ex(names({"INFY", "TCS"}));
    std::atomic<int> trades{0};
    ex.subscribe([&trades](const std::string&, const Event& e) {
        if (std::holds_alternative<TradeExecuted>(e)) ++trades;
    });
    ex.start();
    // Same price and size, but different stocks, so they must NOT trade.
    ex.submit("INFY", limit(1, Side::Sell, 155000, 10));
    ex.submit("TCS",  limit(2, Side::Buy,  155000, 10));
    ex.stop();
    EXPECT_EQ(trades.load(), 0);
    EXPECT_EQ(ex.book("INFY")->order_count(), 1u);
    EXPECT_EQ(ex.book("TCS")->order_count(), 1u);
}

TEST(Exchange, ListenerReceivesTheSymbolName) {
    Exchange ex(names({"INFY", "TCS"}));
    // Only INFY trades, so only one engine thread ever touches this vector.
    std::vector<std::string> traded;
    ex.subscribe([&traded](const std::string& symbol, const Event& e) {
        if (std::holds_alternative<TradeExecuted>(e)) traded.push_back(symbol);
    });
    ex.start();
    ex.submit("INFY", limit(1, Side::Sell, 155000, 10));
    ex.submit("INFY", limit(2, Side::Buy,  155000, 10));
    ex.stop();
    ASSERT_EQ(traded.size(), 1u);
    EXPECT_EQ(traded[0], "INFY");
}

TEST(Exchange, ManyThreadsAcrossManySymbols) {
    const std::vector<std::string> symbols = {"INFY", "TCS", "RELIANCE"};
    constexpr int kThreads = 3;
    constexpr int kRounds = 1000;

    Exchange ex(symbols);
    std::atomic<int> trades{0};
    ex.subscribe([&trades](const std::string&, const Event& e) {
        if (std::holds_alternative<TradeExecuted>(e)) ++trades;
    });
    ex.start();

    std::atomic<OrderId> next_id{1};
    std::vector<std::thread> clients;
    for (int t = 0; t < kThreads; ++t) {
        clients.emplace_back([&] {
            for (int i = 0; i < kRounds; ++i) {
                const Side side = (i % 2 == 0) ? Side::Buy : Side::Sell;
                for (const std::string& symbol : symbols) {
                    ex.submit(symbol, limit(next_id.fetch_add(1), side, 155000, 1));
                }
            }
        });
    }
    for (std::thread& c : clients) c.join();
    ex.stop();

    // For each symbol: half of the orders are buys and half are sells, all
    // at one price and size, so everything must pair up.
    EXPECT_EQ(trades.load(), kThreads * kRounds / 2 * 3);
    for (const std::string& symbol : symbols) {
        EXPECT_EQ(ex.book(symbol)->order_count(), 0u);
    }
}