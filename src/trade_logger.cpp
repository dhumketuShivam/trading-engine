#include "engine/trade_logger.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace engine {

namespace {
constexpr const char* kHeader =
    "trade_id,timestamp_us,symbol,buy_order_id,sell_order_id,price,quantity";
}

TradeLogger::TradeLogger(const std::string& path) {
    namespace fs = std::filesystem;
    const bool is_new = !fs::exists(path) || fs::file_size(path) == 0;

    // Continue numbering after the last trade of an existing log.
    if (!is_new) {
        for (const TradeRecord& rec : read_trade_log(path)) {
            next_trade_id_ = std::max(next_trade_id_.load(), rec.trade_id + 1);
        }
    }

    out_.open(path, std::ios::app);   // app = add to the end of the file
    if (!out_) throw std::runtime_error("cannot open trade log: " + path);
    if (is_new) out_ << kHeader << '\n';

    writer_ = std::thread(&TradeLogger::run, this);
}

void TradeLogger::record(const std::string& symbol, const Trade& trade) {
    using namespace std::chrono;
    TradeRecord rec;
    rec.trade_id = next_trade_id_.fetch_add(1);
    rec.timestamp_us = duration_cast<microseconds>(
        system_clock::now().time_since_epoch()).count();
    rec.symbol = symbol;
    rec.trade = trade;
    queue_.push(std::move(rec));
}

void TradeLogger::stop() {
    queue_.close();
    if (writer_.joinable()) writer_.join();
    out_.flush();
}

void TradeLogger::run() {
    while (auto rec = queue_.pop()) {
        out_ << rec->trade_id << ',' << rec->timestamp_us << ','
             << rec->symbol << ',' << rec->trade.buy_order_id << ','
             << rec->trade.sell_order_id << ',' << rec->trade.price << ','
             << rec->trade.quantity << '\n';
    }
}

std::vector<TradeRecord> read_trade_log(const std::string& path) {
    std::vector<TradeRecord> records;
    std::ifstream in(path);
    std::string line;
    std::getline(in, line);   // skip the header line

    while (std::getline(in, line)) {
        std::istringstream fields(line);
        std::string f[7];
        for (std::string& field : f) std::getline(fields, field, ',');
        if (f[6].empty()) continue;   // ignore a half-written last line

        TradeRecord rec;
        rec.trade_id        = std::stoull(f[0]);
        rec.timestamp_us    = std::stoll(f[1]);
        rec.symbol          = f[2];
        rec.trade.buy_order_id  = std::stoull(f[3]);
        rec.trade.sell_order_id = std::stoull(f[4]);
        rec.trade.price         = std::stoll(f[5]);
        rec.trade.quantity      = static_cast<Quantity>(std::stoul(f[6]));
        records.push_back(std::move(rec));
    }
    return records;
}

} // namespace engine