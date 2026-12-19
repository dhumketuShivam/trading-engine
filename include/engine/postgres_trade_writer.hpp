#pragma once
#include <cstdint>
#include <string>
#include <thread>
#include "engine/order.hpp"
#include "engine/thread_safe_queue.hpp"
#include "engine/trade_logger.hpp"   // for TradeRecord

namespace engine {

// Stores trades in PostgreSQL, in batches, on a background thread.
class PostgresTradeWriter {
public:
    // Connects and creates the `trades` table if needed. Throws on failure.
    explicit PostgresTradeWriter(const std::string& connection_string);
    ~PostgresTradeWriter() { stop(); }
    PostgresTradeWriter(const PostgresTradeWriter&) = delete;
    PostgresTradeWriter& operator=(const PostgresTradeWriter&) = delete;

    // Thread-safe and fast: only queues the trade.
    void record(const std::string& symbol, const Trade& trade);

    // Saves everything still queued, then stops the writer thread.
    void stop();

private:
    void run();   // the writer thread's main loop

    std::string connection_string_;
    ThreadSafeQueue<TradeRecord> queue_;
    std::thread writer_;
};

// Number of rows in the `trades` table. (The table must already exist,
// for example because a PostgresTradeWriter was created.)
std::int64_t count_trades(const std::string& connection_string);

} // namespace engine