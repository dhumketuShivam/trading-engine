#pragma once
#include <atomic>
#include <cstdint>
#include <fstream>
#include <string>
#include <thread>
#include <vector>
#include "engine/order.hpp"
#include "engine/thread_safe_queue.hpp"

namespace engine {

// One executed trade, as stored on disk.
struct TradeRecord {
    std::uint64_t trade_id{};
    std::int64_t  timestamp_us{};   // microseconds since 1970-01-01 UTC
    std::string   symbol;
    Trade         trade;
};

// Appends trades to a CSV file on a background thread.
class TradeLogger {
public:
    explicit TradeLogger(const std::string& path);
    ~TradeLogger() { stop(); }
    TradeLogger(const TradeLogger&) = delete;
    TradeLogger& operator=(const TradeLogger&) = delete;

    // Thread-safe and fast: it only queues the trade. The writer thread
    // does the slow disk work.
    void record(const std::string& symbol, const Trade& trade);

    // Writes everything still queued, then stops the writer thread.
    void stop();

private:
    void run();   // the writer thread's main loop

    std::ofstream out_;
    ThreadSafeQueue<TradeRecord> queue_;
    std::atomic<std::uint64_t> next_trade_id_{1};
    std::thread writer_;
};

// Reads back a CSV file written by TradeLogger.
std::vector<TradeRecord> read_trade_log(const std::string& path);

} // namespace engine