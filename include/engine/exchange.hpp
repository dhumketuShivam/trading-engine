#pragma once
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "engine/async_engine.hpp"

namespace engine {

// One matching engine (and one thread) per stock symbol.
//
// Usage: construct -> subscribe() -> start() -> submit()/cancel() -> stop()
class Exchange {
public:
    using Listener = std::function<void(const std::string& symbol, const Event&)>;

    explicit Exchange(const std::vector<std::string>& symbols);

    // Call before start(). Listeners run on the engine threads, one thread
    // per symbol, possibly at the same time, so a listener must be thread-safe.
    void subscribe(Listener listener);

    void start();
    void stop();

    // Safe to call from any thread. Return false if the symbol is unknown.
    bool submit(const std::string& symbol, Order order);
    bool cancel(const std::string& symbol, OrderId id);

    // Only use after stop(). Returns nullptr for an unknown symbol.
    const OrderBook* book(const std::string& symbol) const;

private:
    std::unordered_map<std::string, std::unique_ptr<AsyncEngine>> engines_;
};

} // namespace engine