#include "engine/async_engine.hpp"

namespace engine {

void AsyncEngine::start() {
    if (worker_.joinable()) return;   // already running
    worker_ = std::thread(&AsyncEngine::run, this);
}

void AsyncEngine::stop() {
    queue_.close();
    if (worker_.joinable()) worker_.join();
}

void AsyncEngine::submit(Order order) { queue_.push(NewOrder{order}); }

void AsyncEngine::cancel(OrderId id) { queue_.push(CancelOrder{id}); }

void AsyncEngine::run() {
    while (auto command = queue_.pop()) {
        if (const auto* n = std::get_if<NewOrder>(&*command)) {
            engine_.submit(n->order, trade_buffer_);
        } else if (const auto* c = std::get_if<CancelOrder>(&*command)) {
            engine_.cancel(c->id);
        }
    }
}

} // namespace engine