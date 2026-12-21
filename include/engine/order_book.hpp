#pragma once
#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <memory_resource>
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
    std::size_t order_count() const { return index_.size(); }
    bool contains(OrderId id) const { return index_.contains(id); }
    Order* best_order(Side side);   // first in line at the best price, or nullptr
    void pop_best(Side side);       // remove that order from the book

private:
    // Declared FIRST: every container below takes its memory from this pool,
    // so it must be created before them and destroyed after them. A book is
    // only ever used by one thread at a time, so the pool needs no locking.
    std::pmr::unsynchronized_pool_resource pool_;

    using Level = std::pmr::list<Order>;  // FIFO queue at one price

    template <typename Book>
    void pop_front(Book& book);   // remove the first order of the best price level

    std::pmr::map<Price, Level, std::greater<Price>> bids_{&pool_};  // highest first
    std::pmr::map<Price, Level> asks_{&pool_};                       // lowest first

    struct Locator {
        Side side;
        Price price;
        Level::iterator it;   // "bookmark" to the order in its list
    };
    std::pmr::unordered_map<OrderId, Locator> index_{&pool_};
};

} // namespace engine