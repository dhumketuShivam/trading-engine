#pragma once
#include <vector>
#include "engine/order.hpp"
#include "engine/order_book.hpp"

namespace engine {

class MatchingEngine {
public:
    // Matches the order against the book. Returns the trades it caused.
    // Any unfilled part of a Limit order rests in the book.
    std::vector<Trade> submit(Order order);

    bool cancel(OrderId id) { return book_.cancel(id); }
    const OrderBook& book() const { return book_; }

private:
    OrderBook book_;
};

} // namespace engine