#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
#include "engine/matching_engine.hpp"

using namespace engine;
using Clock = std::chrono::steady_clock;

namespace {

// Generated up front, so random-number generation is not part of the timing.
// The fixed seed (42) makes every run process exactly the same orders.
std::vector<Order> make_orders(std::size_t count) {
    std::mt19937 rng(42);
    std::uniform_int_distribution<int> percent(0, 99);
    std::uniform_int_distribution<int> tick_offset(-20, 20);
    std::uniform_int_distribution<Quantity> pick_qty(1, 100);

    std::vector<Order> orders;
    orders.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        Order o;
        o.id       = i + 1;
        o.side     = (percent(rng) < 50) ? Side::Buy : Side::Sell;
        o.type     = (percent(rng) < 90) ? OrderType::Limit : OrderType::Market;
        o.price    = 155000 + tick_offset(rng) * 5;
        o.quantity = pick_qty(rng);
        orders.push_back(o);
    }
    return orders;
}

// p is between 0 and 100. `sorted` must be sorted ascending.
double percentile(const std::vector<std::uint32_t>& sorted, double p) {
    const auto index = static_cast<std::size_t>(p / 100.0 * (sorted.size() - 1));
    return sorted[index];
}

struct Result {
    double orders_per_sec;
    std::uint64_t trades;
};

// Runs every order through a fresh engine. `reuse` chooses the API:
//   false: submit(order) returns a new std::vector<Trade> on every call
//   true:  submit(order, buffer) reuses one vector
Result measure(const std::vector<Order>& orders, bool reuse) {
    MatchingEngine engine;
    std::vector<Trade> buffer;
    std::uint64_t trades = 0;

    const auto begin = Clock::now();
    if (reuse) {
        for (const Order& o : orders) {
            engine.submit(o, buffer);
            trades += buffer.size();
        }
    } else {
        for (const Order& o : orders) trades += engine.submit(o).size();
    }
    const double seconds =
        std::chrono::duration<double>(Clock::now() - begin).count();
    return {static_cast<double>(orders.size()) / seconds, trades};
}

} // namespace

int main(int argc, char** argv) {
    const std::size_t count =
        (argc > 1) ? std::strtoull(argv[1], nullptr, 10) : 1000000;
    const std::vector<Order> orders = make_orders(count);

    // Warm-up: lets CPU caches and branch predictors settle. Not reported.
    {
        const std::size_t n = std::min<std::size_t>(count, 50000);
        const std::vector<Order> warm(orders.begin(), orders.begin() + n);
        measure(warm, false);
        measure(warm, true);
    }

    // Throughput: alternate the two versions 3 times and keep the best of
    // each, which removes most of the random noise.
    double best_returning = 0;
    double best_reusing = 0;
    std::uint64_t trades = 0;
    for (int round = 0; round < 3; ++round) {
        const Result a = measure(orders, false);
        const Result b = measure(orders, true);
        best_returning = std::max(best_returning, a.orders_per_sec);
        best_reusing = std::max(best_reusing, b.orders_per_sec);
        trades = b.trades;
    }

    // Latency: time every single submit() call (using the reusable buffer).
    std::vector<std::uint32_t> latency_ns;
    latency_ns.reserve(count);
    {
        MatchingEngine engine;
        std::vector<Trade> buffer;
        for (const Order& o : orders) {
            const auto t0 = Clock::now();
            engine.submit(o, buffer);
            const auto t1 = Clock::now();
            latency_ns.push_back(static_cast<std::uint32_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
        }
    }
    std::sort(latency_ns.begin(), latency_ns.end());

    std::printf("=== Matching engine benchmark (1 thread, no queue, no disk) ===\n");
    std::printf("Orders:       %zu\n", count);
    std::printf("Trades:       %llu\n", static_cast<unsigned long long>(trades));
    std::printf("Throughput (submit returns a vector):  %.0f orders/sec\n", best_returning);
    std::printf("Throughput (submit reuses a buffer):   %.0f orders/sec\n", best_reusing);
    std::printf("Latency of one submit() call, in nanoseconds:\n");
    std::printf("  p50    %8.0f\n", percentile(latency_ns, 50));
    std::printf("  p90    %8.0f\n", percentile(latency_ns, 90));
    std::printf("  p99    %8.0f\n", percentile(latency_ns, 99));
    std::printf("  p99.9  %8.0f\n", percentile(latency_ns, 99.9));
    std::printf("  max    %8u\n", latency_ns.back());
    return 0;
}