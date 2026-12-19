#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <variant>
#include <vector>
#include <filesystem>
#include "engine/exchange.hpp"
#include <memory>
#include "engine/postgres_trade_writer.hpp"
#include "engine/trade_logger.hpp"

using namespace engine;

namespace {

struct Stock {
    std::string symbol;
    Price mid;   // starting price in paise
};

std::string rupees(Price p) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%lld.%02lld",
                  static_cast<long long>(p / 100),
                  static_cast<long long>(p % 100));
    return buf;
}

std::string price_or_dash(std::optional<Price> p) {
    return p ? rupees(*p) : "-";
}

} // namespace

int main(int argc, char** argv) {
    const int orders_per_client = (argc > 1) ? std::atoi(argv[1]) : 100000;
    constexpr int kClients = 4;

    const std::vector<Stock> stocks = {
        {"RELIANCE", 245000}, {"INFY", 155000},
        {"TCS", 380000},      {"HDFCBANK", 165000}};

    std::vector<std::string> symbols;
    for (const Stock& s : stocks) symbols.push_back(s.symbol);

    // Counters that several engine threads update at once, so atomic.
    // (Declared before the exchange so they outlive its threads.)
    std::atomic<std::uint64_t> accepted{0};
    std::atomic<std::uint64_t> rejected{0};
    std::atomic<std::uint64_t> cancelled{0};
    std::atomic<std::uint64_t> trades{0};
    std::unordered_map<std::string, std::atomic<std::uint64_t>> trades_by_symbol;
    for (const std::string& s : symbols) trades_by_symbol[s];

    std::filesystem::remove("trades.csv");   // start each run with a fresh file
    TradeLogger logger("trades.csv");

    
    // Optional: also store trades in PostgreSQL when TRADING_DB is set.
    std::unique_ptr<PostgresTradeWriter> db;
    if (const char* url = std::getenv("TRADING_DB")) {
        db = std::make_unique<PostgresTradeWriter>(url);
    }

    Exchange exchange(symbols);
    exchange.subscribe([&](const std::string& symbol, const Event& event) {
        if (std::holds_alternative<OrderAccepted>(event)) {
            ++accepted;
        } else if (std::holds_alternative<OrderRejected>(event)) {
            ++rejected;
        } else if (std::holds_alternative<OrderCancelled>(event)) {
            ++cancelled;
        } else if (const auto* t = std::get_if<TradeExecuted>(&event)) {
            ++trades;
            ++trades_by_symbol.at(symbol);
            logger.record(symbol, t->trade);
            if (db) db->record(symbol, t->trade);
        }
    });

    std::atomic<OrderId> next_id{1};
    exchange.start();
    const auto begin = std::chrono::steady_clock::now();

    std::vector<std::thread> clients;
    for (int c = 0; c < kClients; ++c) {
        clients.emplace_back([&, c] {
            std::mt19937 rng(1000 + c);   // each client has its own generator
            std::uniform_int_distribution<std::size_t> pick_stock(0, stocks.size() - 1);
            std::uniform_int_distribution<int> percent(0, 99);
            std::uniform_int_distribution<int> tick_offset(-20, 20);
            std::uniform_int_distribution<Quantity> pick_qty(1, 100);

            for (int i = 0; i < orders_per_client; ++i) {
                const Stock& stock = stocks[pick_stock(rng)];
                Order order;
                order.id       = next_id.fetch_add(1);
                order.side     = (percent(rng) < 50) ? Side::Buy : Side::Sell;
                order.type     = (percent(rng) < 90) ? OrderType::Limit
                                                     : OrderType::Market;
                order.price    = stock.mid + tick_offset(rng) * 5;  // 5-paise ticks
                order.quantity = pick_qty(rng);
                exchange.submit(stock.symbol, order);
            }
        });
    }
    for (std::thread& client : clients) client.join();
    exchange.stop();   // waits until every queued order has been processed
    const auto matched = std::chrono::steady_clock::now();
    logger.stop();     // waits until every trade is written to disk
    if (db) db->stop();   // waits until every trade is saved in PostgreSQL

    const auto end = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(end - begin).count();
    const double match_seconds = std::chrono::duration<double>(matched - begin).count();
    const std::uint64_t total_orders =
        static_cast<std::uint64_t>(kClients) * orders_per_client;

    std::printf("\n=== Simulation finished ===\n");
    std::printf("Orders sent:       %llu\n", static_cast<unsigned long long>(total_orders));
    std::printf("  accepted:        %llu\n", static_cast<unsigned long long>(accepted.load()));
    std::printf("  rejected:        %llu\n", static_cast<unsigned long long>(rejected.load()));
    std::printf("Trades executed:   %llu\n", static_cast<unsigned long long>(trades.load()));
    std::printf("Orders cancelled:  %llu (unfilled market orders)\n",
                static_cast<unsigned long long>(cancelled.load()));
    std::printf("Matching done in:  %.3f s  (%.0f orders/sec)\n", match_seconds,
                static_cast<double>(total_orders) / match_seconds);
    std::printf("Everything saved:  %.3f s  (%.0f orders/sec)\n", seconds,
                static_cast<double>(total_orders) / seconds);

    std::printf("\n%-10s %8s %10s %12s %12s\n",
                "SYMBOL", "TRADES", "RESTING", "BEST BID", "BEST ASK");
    for (const Stock& s : stocks) {
        const OrderBook* book = exchange.book(s.symbol);
        std::printf("%-10s %8llu %10zu %12s %12s\n", s.symbol.c_str(),
                    static_cast<unsigned long long>(trades_by_symbol.at(s.symbol).load()),
                    book->order_count(),
                    price_or_dash(book->best_bid()).c_str(),
                    price_or_dash(book->best_ask()).c_str());
    }
    return 0;
}