#pragma once
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <unordered_map>
#include "engine/order.hpp"

namespace engine {

class OrderBook {
public:
    bool add(const Order& order);   // false if this id already exists
    bool cancel(OrderId id);        // false if id not found

    std::optional<Price> best_bid() const;
    std::optional<Price> best_ask() const;

    Quantity volume_at(Side side, Price price) const;
    bool contains(OrderId id) const { return index_.contains(id); }
    Order* best_order(Side side);   // first in line at the best price, or nullptr
    void pop_best(Side side);       // remove that order from the book
    std::size_t order_count() const { return index_.size(); }

private:
    using Level = std::list<Order>;  // FIFO queue at one price
    
    template <typename Book>
    void pop_front(Book& book);   // remove the first order of the best price level

    std::map<Price, Level, std::greater<Price>> bids_;  // highest first
    std::map<Price, Level> asks_;                       // lowest first

    struct Locator {
        Side side;
        Price price;
        Level::iterator it;   // "bookmark" to the order in its list
    };
    std::unordered_map<OrderId, Locator> index_;
};

} // namespace engine