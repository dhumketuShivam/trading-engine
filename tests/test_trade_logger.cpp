#include <gtest/gtest.h>
#include <atomic>
#include <filesystem>
#include <set>
#include <string>
#include <thread>
#include <variant>
#include <vector>
#include "engine/exchange.hpp"
#include "engine/trade_logger.hpp"

using namespace engine;

// A fresh temporary file path (any old file with that name is deleted).
static std::string temp_path(const std::string& name) {
    auto path = std::filesystem::temp_directory_path() /
                ("trading_engine_" + name + ".csv");
    std::filesystem::remove(path);
    return path.string();
}

static Order limit(OrderId id, Side side, Price price, Quantity qty) {
    return Order{.id = id, .side = side, .type = OrderType::Limit,
                 .price = price, .quantity = qty};
}

TEST(TradeLogger, WritesTradesAndReadsThemBack) {
    const std::string path = temp_path("roundtrip");
    {
        TradeLogger logger(path);
        logger.record("INFY", Trade{1, 2, 155000, 10});
        logger.record("TCS",  Trade{3, 4, 380000, 5});
    }   // the destructor writes everything out
    auto records = read_trade_log(path);
    ASSERT_EQ(records.size(), 2u);
    EXPECT_EQ(records[0].symbol, "INFY");
    EXPECT_EQ(records[0].trade.buy_order_id, 1u);
    EXPECT_EQ(records[0].trade.sell_order_id, 2u);
    EXPECT_EQ(records[0].trade.price, 155000);
    EXPECT_EQ(records[0].trade.quantity, 10u);
    EXPECT_GT(records[0].timestamp_us, 0);
    EXPECT_EQ(records[1].symbol, "TCS");
    EXPECT_NE(records[0].trade_id, records[1].trade_id);
    std::filesystem::remove(path);
}

TEST(TradeLogger, EmptyLogHasNoRecords) {
    const std::string path = temp_path("empty");
    { TradeLogger logger(path); }
    EXPECT_TRUE(read_trade_log(path).empty());
    std::filesystem::remove(path);
}

TEST(TradeLogger, ReopeningAppendsAndContinuesTradeIds) {
    const std::string path = temp_path("append");
    { TradeLogger logger(path); logger.record("INFY", Trade{1, 2, 155000, 10}); }
    { TradeLogger logger(path); logger.record("INFY", Trade{3, 4, 155100, 20}); }
    auto records = read_trade_log(path);
    ASSERT_EQ(records.size(), 2u);
    EXPECT_NE(records[0].trade_id, records[1].trade_id);
    EXPECT_EQ(records[1].trade.quantity, 20u);
    std::filesystem::remove(path);
}

TEST(TradeLogger, ExchangeTradesAreAllPersisted) {
    const std::string path = temp_path("exchange");
    const std::vector<std::string> symbols = {"INFY", "TCS", "RELIANCE"};
    constexpr int kThreads = 3;
    constexpr int kRounds = 1000;

    {
        TradeLogger logger(path);   // declared first, so it outlives the exchange
        Exchange ex(symbols);
        ex.subscribe([&logger](const std::string& symbol, const Event& e) {
            if (const auto* t = std::get_if<TradeExecuted>(&e)) {
                logger.record(symbol, t->trade);
            }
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
        logger.stop();
    }

    auto records = read_trade_log(path);
    EXPECT_EQ(records.size(), static_cast<std::size_t>(kThreads * kRounds / 2 * 3));

    std::set<std::uint64_t> ids;
    for (const TradeRecord& r : records) ids.insert(r.trade_id);
    EXPECT_EQ(ids.size(), records.size());   // every trade id is unique
    std::filesystem::remove(path);
}