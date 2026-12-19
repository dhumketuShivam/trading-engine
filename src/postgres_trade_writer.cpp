#include "engine/postgres_trade_writer.hpp"
#include <libpq-fe.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace engine {

namespace {

using Clock = std::chrono::steady_clock;

// Reads a number from an environment variable, or returns `fallback`.
std::size_t env_size(const char* name, std::size_t fallback) {
    const char* value = std::getenv(name);
    if (value == nullptr || *value == '\0') return fallback;
    const unsigned long long parsed = std::strtoull(value, nullptr, 10);
    return parsed > 0 ? static_cast<std::size_t>(parsed) : fallback;
}


// Reads a yes/no setting: unset means `fallback`, "0" means no, anything else means yes.
bool env_flag(const char* name, bool fallback) {
    const char* value = std::getenv(name);
    if (value == nullptr || *value == '\0') return fallback;
    return std::string(value) != "0";
}

// libpq is a C library: things must be freed by hand. These small wrappers
// (RAII again!) free them automatically when they go out of scope.
struct ConnDeleter {
    void operator()(PGconn* c) const { PQfinish(c); }
};
using Connection = std::unique_ptr<PGconn, ConnDeleter>;

struct ResultDeleter {
    void operator()(PGresult* r) const { PQclear(r); }
};
using Result = std::unique_ptr<PGresult, ResultDeleter>;

Connection connect(const std::string& connection_string) {
    Connection conn(PQconnectdb(connection_string.c_str()));
    if (PQstatus(conn.get()) != CONNECTION_OK) {
        throw std::runtime_error(std::string("PostgreSQL connection failed: ") +
                                 PQerrorMessage(conn.get()));
    }
    return conn;
}

// Runs one SQL command and throws if it fails.
Result run_sql(PGconn* conn, const std::string& sql) {
    Result result(PQexec(conn, sql.c_str()));
    const ExecStatusType status = PQresultStatus(result.get());
    if (status != PGRES_COMMAND_OK && status != PGRES_TUPLES_OK) {
        throw std::runtime_error(std::string("SQL failed: ") + PQerrorMessage(conn));
    }
    return result;
}

// Wraps text in quotes and escapes it, so it is safe to put inside SQL.
std::string quote(PGconn* conn, const std::string& text) {
    char* escaped = PQescapeLiteral(conn, text.c_str(), text.size());
    if (escaped == nullptr) {
        throw std::runtime_error(std::string("cannot escape text: ") +
                                 PQerrorMessage(conn));
    }
    std::string result(escaped);
    PQfreemem(escaped);
    return result;
}

// ---- Mode 1: one big INSERT statement per batch -------------------------

std::string insert_statement(PGconn* conn, const std::vector<TradeRecord>& batch) {
    std::string sql =
        "INSERT INTO trades "
        "(executed_at, symbol, buy_order_id, sell_order_id, price, quantity) VALUES ";
    bool first = true;
    for (const TradeRecord& r : batch) {
        if (!first) sql += ',';
        first = false;
        sql += "(TIMESTAMPTZ 'epoch' + ";
        sql += std::to_string(r.timestamp_us);
        sql += " * INTERVAL '1 microsecond',";
        sql += quote(conn, r.symbol);
        sql += ',';
        sql += std::to_string(r.trade.buy_order_id);
        sql += ',';
        sql += std::to_string(r.trade.sell_order_id);
        sql += ',';
        sql += std::to_string(r.trade.price);
        sql += ',';
        sql += std::to_string(r.trade.quantity);
        sql += ')';
    }
    return sql;
}

// ---- Mode 2: COPY, PostgreSQL's bulk loader -----------------------------

// "2026-12-19 11:24:52.431258+00" from microseconds since 1970.
std::string format_timestamp(std::int64_t microseconds) {
    const std::time_t seconds = static_cast<std::time_t>(microseconds / 1000000);
    const int micros = static_cast<int>(microseconds % 1000000);
    std::tm utc{};
    gmtime_r(&seconds, &utc);
    char buf[48];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d:%02d.%06d+00",
                  utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
                  utc.tm_hour, utc.tm_min, utc.tm_sec, micros);
    return buf;
}

// In COPY's text format, tab and newline separate fields and rows, so
// they (and the backslash) must be escaped inside text values.
void append_escaped(std::string& out, const std::string& text) {
    for (const char c : text) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '\t': out += "\\t";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            default:   out += c;
        }
    }
}

// One line per trade, fields separated by tabs.
std::string copy_data(const std::vector<TradeRecord>& batch) {
    std::string data;
    data.reserve(batch.size() * 64);
    for (const TradeRecord& r : batch) {
        data += format_timestamp(r.timestamp_us);
        data += '\t';
        append_escaped(data, r.symbol);
        data += '\t';
        data += std::to_string(r.trade.buy_order_id);
        data += '\t';
        data += std::to_string(r.trade.sell_order_id);
        data += '\t';
        data += std::to_string(r.trade.price);
        data += '\t';
        data += std::to_string(r.trade.quantity);
        data += '\n';
    }
    return data;
}

void send_copy(PGconn* conn, const std::string& data) {
    Result start(PQexec(conn,
        "COPY trades (executed_at, symbol, buy_order_id, sell_order_id, "
        "price, quantity) FROM STDIN"));
    if (PQresultStatus(start.get()) != PGRES_COPY_IN) {
        throw std::runtime_error(std::string("COPY could not start: ") +
                                 PQerrorMessage(conn));
    }
    if (PQputCopyData(conn, data.data(), static_cast<int>(data.size())) != 1 ||
        PQputCopyEnd(conn, nullptr) != 1) {
        throw std::runtime_error(std::string("COPY failed while sending: ") +
                                 PQerrorMessage(conn));
    }
    Result done(PQgetResult(conn));
    if (PQresultStatus(done.get()) != PGRES_COMMAND_OK) {
        throw std::runtime_error(std::string("COPY failed: ") + PQerrorMessage(conn));
    }
    while (PGresult* extra = PQgetResult(conn)) PQclear(extra);   // drain
}

constexpr const char* kCreateTable = R"sql(
CREATE TABLE IF NOT EXISTS trades (
    trade_id      BIGSERIAL   PRIMARY KEY,
    executed_at   TIMESTAMPTZ NOT NULL,
    symbol        TEXT        NOT NULL,
    buy_order_id  BIGINT      NOT NULL,
    sell_order_id BIGINT      NOT NULL,
    price         BIGINT      NOT NULL,
    quantity      INTEGER     NOT NULL
))sql";

constexpr const char* kCreateIndex = R"sql(
CREATE INDEX IF NOT EXISTS trades_symbol_time ON trades (symbol, executed_at))sql";

} // namespace

PostgresTradeWriter::PostgresTradeWriter(const std::string& connection_string)
    : connection_string_(connection_string) {
    {   // Connect once here, so a bad connection string fails immediately.
        Connection conn = connect(connection_string_);
        run_sql(conn.get(), kCreateTable);
        run_sql(conn.get(), kCreateIndex);
    }
    writer_ = std::thread(&PostgresTradeWriter::run, this);
}

void PostgresTradeWriter::record(const std::string& symbol, const Trade& trade) {
    using namespace std::chrono;
    TradeRecord rec;   // rec.trade_id stays unused: PostgreSQL numbers the rows
    rec.timestamp_us = duration_cast<microseconds>(
        system_clock::now().time_since_epoch()).count();
    rec.symbol = symbol;
    rec.trade = trade;
    queue_.push(std::move(rec));
}

void PostgresTradeWriter::stop() {
    queue_.close();
    if (writer_.joinable()) writer_.join();
}

void PostgresTradeWriter::run() {
    try {
        Connection conn = connect(connection_string_);

        // Tunable settings. The defaults are the fastest SAFE combination
        // we measured (see the benchmark results in the README).
        const std::size_t batch_size = env_size("TRADING_DB_BATCH", 5000);
        const bool use_copy    = env_flag("TRADING_DB_COPY", true);
        const bool print_stats = env_flag("TRADING_DB_STATS", false);
        if (env_flag("TRADING_DB_ASYNC_COMMIT", false)) {
            run_sql(conn.get(), "SET synchronous_commit = off");
        }

        double build_seconds = 0;   // time spent preparing the text to send
        double send_seconds = 0;    // time spent waiting for the database
        std::size_t rows = 0;
        std::size_t batches = 0;

        std::vector<TradeRecord> batch;
        while (queue_.pop_batch(batch, batch_size)) {
            const auto t0 = Clock::now();
            const std::string payload =
                use_copy ? copy_data(batch) : insert_statement(conn.get(), batch);
            const auto t1 = Clock::now();
            if (use_copy) send_copy(conn.get(), payload);
            else          run_sql(conn.get(), payload);
            const auto t2 = Clock::now();

            build_seconds += std::chrono::duration<double>(t1 - t0).count();
            send_seconds  += std::chrono::duration<double>(t2 - t1).count();
            rows += batch.size();
            ++batches;
        }

        if (print_stats) {
            std::fprintf(stderr,
                "PostgresTradeWriter: %s, %zu rows in %zu batches | "
                "building text %.2f s | database %.2f s\n",
                use_copy ? "COPY" : "INSERT", rows, batches,
                build_seconds, send_seconds);
        }
    } catch (const std::exception& e) {
        std::cerr << "PostgresTradeWriter stopped: " << e.what() << '\n';
    }
}

std::int64_t count_trades(const std::string& connection_string) {
    Connection conn = connect(connection_string);
    Result result = run_sql(conn.get(), "SELECT COUNT(*) FROM trades");
    return std::stoll(PQgetvalue(result.get(), 0, 0));
}

} // namespace engine