#include "engine/postgres_trade_writer.hpp"
#include <libpq-fe.h>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace engine {

namespace {

// Reads a number from an environment variable, or returns `fallback`.
std::size_t env_size(const char* name, std::size_t fallback) {
    const char* value = std::getenv(name);
    if (value == nullptr || *value == '\0') return fallback;
    const unsigned long long parsed = std::strtoull(value, nullptr, 10);
    return parsed > 0 ? static_cast<std::size_t>(parsed) : fallback;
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

// Builds ONE statement that inserts the whole batch. A single statement is
// atomic: either every row of the batch is saved, or none of them.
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

        // Experiment knobs (defaults = the original behaviour).
        const std::size_t batch_size = env_size("TRADING_DB_BATCH", 500);
        if (env_size("TRADING_DB_ASYNC_COMMIT", 0) == 1) {
            run_sql(conn.get(), "SET synchronous_commit = off");
        }

        std::vector<TradeRecord> batch;
        while (queue_.pop_batch(batch, batch_size)) {
            run_sql(conn.get(), insert_statement(conn.get(), batch));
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