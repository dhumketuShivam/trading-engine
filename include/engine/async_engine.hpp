#pragma once
#include <thread>
#include <variant>
#include "engine/matching_engine.hpp"
#include "engine/thread_safe_queue.hpp"

namespace engine {

// Runs a MatchingEngine on its own thread. Any number of other threads can
// send orders; only the engine thread ever touches the order book.
//
// Usage: construct -> subscribe to events() -> start() -> submit()/cancel()
//        -> stop() (also called automatically by the destructor).
class AsyncEngine {
public:
    AsyncEngine() = default;
    ~AsyncEngine() { stop(); }
    AsyncEngine(const AsyncEngine&) = delete;
    AsyncEngine& operator=(const AsyncEngine&) = delete;

    // Subscribe BEFORE calling start(). Listeners run on the engine thread.
    EventBus& events() { return engine_.events(); }

    void start();
    void stop();   // processes everything already queued, then stops the thread

    // Safe to call from any thread.
    void submit(Order order);
    void cancel(OrderId id);

    // Only read this after stop().
    const OrderBook& book() const { return engine_.book(); }

private:
    struct NewOrder    { Order order; };
    struct CancelOrder { OrderId id; };
    using Command = std::variant<NewOrder, CancelOrder>;

    void run();   // the engine thread's main loop

    MatchingEngine engine_;
    std::vector<Trade> trade_buffer_;   // reused for every order
    ThreadSafeQueue<Command> queue_;
    std::thread worker_;
};

} // namespace engine