# Trading Engine

![CI](https://github.com/dhumketuShivam/trading-engine/actions/workflows/ci.yml/badge.svg)

A simulated stock exchange and matching engine in modern C++20: price-time priority matching, an event-driven design, one engine thread per symbol, and persistent trade history in CSV and PostgreSQL.

I built it to learn and demonstrate systems engineering: data structures, concurrency, and performance work driven by measurement. It is inspired by the systems behind brokers like Zerodha, but it is a learning project, not a production exchange.

## Highlights

- **Limit and market orders** with strict **price-time priority**; trades execute at the resting order's price
- **Order book** built from `std::map` (sorted price levels), `std::list` (FIFO queue per level) and `std::unordered_map` (cancel by order id without scanning the book)
- **Event-driven**: the engine publishes `OrderAccepted`, `OrderRejected`, `TradeExecuted` and `OrderCancelled` events; any number of listeners react to them
- **Single-writer concurrency**: one engine thread per symbol owns its order book, so matching needs no locks; clients on any thread just enqueue orders
- **Multi-symbol exchange** and a random **market simulator**
- **Persistent trade history** in a CSV log and in PostgreSQL (bulk `COPY`), written by background threads so the engine never waits for disk
- **45 unit and integration tests**, clean under **ThreadSanitizer**, built and tested by CI on every push

## Architecture

```mermaid
flowchart LR
    clients["Client threads"] -->|"submit(symbol, order)"| exchange["Exchange (routes by symbol)"]
    exchange --> q1["Queue: INFY"] --> e1["Engine thread: INFY<br/>MatchingEngine + OrderBook"]
    exchange --> q2["Queue: TCS"] --> e2["Engine thread: TCS<br/>MatchingEngine + OrderBook"]
    e1 -->|events| bus["Event listeners"]
    e2 -->|events| bus
    bus --> csv["TradeLogger<br/>writer thread, CSV file"]
    bus --> pg["PostgresTradeWriter<br/>writer thread, COPY in batches"]
```

### Key design decisions

- **Prices are integers** (paise, so Rs 1550.25 is `155025`). Floating point cannot represent money exactly.
- **Single writer per order book.** Only one thread ever touches a book, so matching is lock-free and deterministic. The only synchronized structure is the queue in front of each engine.
- **The engine never waits for I/O.** Persistence listeners only push a record onto a queue; separate writer threads do the slow disk and database work.
- **Price-time priority** comes straight from the containers: the sorted `map` gives best price first, and the FIFO `list` at each price gives first come, first served.
- **A reusable trade buffer.** `submit(order, trades)` fills a vector the caller owns, avoiding a heap allocation per order.

## Performance

Measured on: **Intel(R) Core(TM) i5-10300H CPU @ 2.50GHz**, 8 logical cores, WSL2 (Ubuntu), GCC 15.2, Release build.

Methodology: the benchmark takes the best of 3 passes after a warm-up, and I repeat it 5 times and take the median. Results inside one session agree within about 3%, but the **same code measured about 8% apart in different sessions**, so I only compare variants measured in the same run.

### Matching engine alone

One thread, no queue, no disk. 1,000,000 pre-generated random orders (90% limit, 10% market, fixed seed), about 859,000 resulting trades.

| Metric | Result |
|---|---|
| Throughput | **~7.1 million orders/sec** (7.0 to 7.8 M across sessions) |
| Latency p50 | ~100 ns |
| Latency p90 | ~300 ns |
| Latency p99 | ~500 ns |
| Latency p99.9 | ~800 ns |

Latency is the time of one `submit()` call. The clock on this machine ticks in steps of about 100 ns, so treat these as approximate. The maximum (milliseconds) is operating-system scheduling noise and is not reported.

### Full pipeline (simulator)

400,000 random orders from 4 client threads across 4 symbols (4 engine threads), about 344,000 resulting trades. Every row except the first also writes `trades.csv`.

| Configuration | Matching finished | Everything saved | End-to-end orders/sec |
|---|---|---|---|
| No persistence (early build, before the listeners existed) | 0.08 s | 0.08 s | ~5.0 M |
| CSV log only | ~0.24 s | ~0.38 s | ~1.1 M |
| + PostgreSQL `INSERT`, batch 500 | ~0.40 s | 5.7 s | ~70 K |
| + PostgreSQL `COPY`, batch 500 | ~0.39 s | 3.1 s | ~130 K |
| + `COPY`, batch 5,000 (**default**) | ~0.38 s | ~2.0 s | ~200 K |
| + `COPY`, batch 5,000, async commit | ~0.39 s | 1.8 s | ~225 K |

The persistence rows were measured during the database tuning phase, and the default row was re-measured at the end.

### What I tried

| Change | Result |
|---|---|
| Reuse one trade buffer instead of returning a new `std::vector` per order | **Kept.** 10 to 17% faster, measured in the same run as the old version |
| Remove the filled order directly instead of going through `cancel()` | Kept. Does less work, but the gain (about 3%) is within session-to-session noise |
| Pooled allocator (`std::pmr`) for the order book | **Reverted.** 19 to 26% *slower*: glibc's allocator is already fast for this pattern, and the pool added overhead |
| PostgreSQL: `INSERT` with many rows, then `COPY` | **Kept.** Database time fell from about 5.5 s to about 2.9 s |
| Batch size 500, then 5,000 | Kept for `COPY` (3.1 s to 2.4 s); no effect for `INSERT` |
| `synchronous_commit = off` | Opt-in only. About 25% faster, but can lose the last fraction of a second of trades after a power loss |

What the measurements taught me:

- Persistence dominates the total time, but the engine threads are never blocked by it: matching finishes in under half a second in every row.
- Building the SQL text was cheap (0.05 s). The cost was PostgreSQL parsing a huge `INSERT`.
- Running 4 clients + 4 engines + 2 writers + PostgreSQL on 8 cores oversubscribes the CPU, which likely explains why matching takes about 0.4 s with the database running versus about 0.24 s without.

## Build and run

Requires a C++20 compiler (GCC 11+), CMake 3.20+, Ninja, and the PostgreSQL client library. On Ubuntu or WSL:

```bash
sudo apt install build-essential cmake ninja-build pkg-config libpq-dev
git clone https://github.com/dhumketuShivam/trading-engine.git
cd trading-engine
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Programs (always benchmark with a Release build):

```bash
./build/demo                 # a few orders, printing every event
./build/simulator [N]        # N orders per client thread (default 100000); writes trades.csv
./build/bench_matching [N]   # single-thread engine benchmark with latency percentiles
```

### PostgreSQL (optional)

Everything works without a database. To also store trades in PostgreSQL, create a database and point `TRADING_DB` at it. The tests in the Postgres suite skip themselves when it is not set.

```bash
export TRADING_DB="host=localhost dbname=trading user=trader password=YOUR_PASSWORD"
```

| Variable | Default | Meaning |
|---|---|---|
| `TRADING_DB` | unset | PostgreSQL connection string; enables database storage |
| `TRADING_DB_COPY` | `1` | `1` = bulk `COPY`, `0` = batched `INSERT` |
| `TRADING_DB_BATCH` | `5000` | trades per database batch |
| `TRADING_DB_ASYNC_COMMIT` | `0` | `1` = `synchronous_commit = off` (faster, less durable) |
| `TRADING_DB_STATS` | `0` | `1` = print time spent building text vs waiting for the database |

## Tests

45 tests cover the order, order book, matching engine (price-time priority, partial fills, market order sweeps, cancels), events, the multi-threaded engine and exchange, the CSV logger and PostgreSQL storage. The concurrent tests fire thousands of orders from several threads at once and check that every order pairs up exactly.

To check for data races with ThreadSanitizer:

```bash
cmake -S . -B build-tsan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-fsanitize=thread -g"
cmake --build build-tsan
./build-tsan/engine_tests
```

## Project layout

```
include/engine/   public headers (order, order book, matching engine, events, exchange, loggers)
src/              implementations
tests/            GoogleTest unit and integration tests
apps/             demo and market simulator
benchmarks/       single-thread matching benchmark
```

## Limitations and future work

- Orders arrive through an in-process API only; there is no network gateway or FIX protocol.
- No order amendment, stop orders, or time-in-force options (IOC, FOK).
- The book lives in memory and is not rebuilt after a restart; a write-ahead journal of incoming orders would fix that.
- The queues are mutex-based; a lock-free ring buffer could cut hand-off cost.
- If the database connection drops, the writer logs an error and stops; production code would retry.

## License

MIT, see [LICENSE](LICENSE).