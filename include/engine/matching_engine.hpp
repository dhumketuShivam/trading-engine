#pragma once
#include <vector>
#include "engine/event_bus.hpp"
#include "engine/order.hpp"
#include "engine/order_book.hpp"

namespace engine {

class MatchingEngine {
public:
    // Matches the order against the book and returns the trades it caused.
    // Any unfilled part of a Limit order rests in the book.
    std::vector<Trade> submit(Order order);

    // Same, but writes the trades into `trades` (clearing it first). A caller
    // that submits many orders can reuse one vector and avoid a heap
    // allocation on every call.
    void submit(Order order, std::vector<Trade>& trades);

    bool cancel(OrderId id);

    EventBus& events() { return bus_; }
    const OrderBook& book() const { return book_; }

private:
    OrderBook book_;
    EventBus bus_;
};

} // namespace engine