#include <gtest/gtest.h>
#include <atomic>
#include <cstdlib>
#include <string>
#include <thread>
#include <variant>
#include <vector>
#include "engine/exchange.hpp"
#include "engine/postgres_trade_writer.hpp"

using namespace engine;

static Order limit(OrderId id, Side side, Price price, Quantity qty) {
    return Order{.id = id, .side = side, .type = OrderType::Limit,
                 .price = price, .quantity = qty};
}

// Returns the connection string, or nullptr if the database isn't configured.
static const char* db_url() { return std::getenv("TRADING_DB"); }

TEST(Postgres, WritesTradesToTheDatabase) {
    if (!db_url()) GTEST_SKIP() << "TRADING_DB is not set";
    const std::string url = db_url();

    PostgresTradeWriter writer(url);          // also creates the table
    const std::int64_t before = count_trades(url);
    writer.record("INFY", Trade{1, 2, 155000, 10});
    writer.record("TCS",  Trade{3, 4, 380000, 5});
    writer.record("INFY", Trade{5, 6, 155100, 7});
    writer.stop();

    EXPECT_EQ(count_trades(url) - before, 3);
}

TEST(Postgres, ExchangeTradesAreAllStored) {
    if (!db_url()) GTEST_SKIP() << "TRADING_DB is not set";
    const std::string url = db_url();

    const std::vector<std::string> symbols = {"INFY", "TCS", "RELIANCE"};
    constexpr int kThreads = 3;
    constexpr int kRounds = 1000;

    PostgresTradeWriter writer(url);          // declared first: outlives the exchange
    const std::int64_t before = count_trades(url);
    {
        Exchange ex(symbols);
        ex.subscribe([&writer](const std::string& symbol, const Event& e) {
            if (const auto* t = std::get_if<TradeExecuted>(&e)) {
                writer.record(symbol, t->trade);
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
    }
    writer.stop();

    EXPECT_EQ(count_trades(url) - before, kThreads * kRounds / 2 * 3);
}