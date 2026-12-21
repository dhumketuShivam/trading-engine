#include "engine/order_book.hpp"
#include <iterator>

namespace engine {

namespace {  // helpers visible only in this file

template <typename Book, typename Iterator>
void remove_order(Book& book, Price price, Iterator it) {
    auto level = book.find(price);
    level->second.erase(it);
    if (level->second.empty()) {
        book.erase(level);   // no orders left at this price
    }
}

template <typename Book>
Quantity level_volume(const Book& book, Price price) {
    auto level = book.find(price);
    if (level == book.end()) return 0;
    Quantity total = 0;
    for (const Order& o : level->second) total += o.remaining();
    return total;
}


template <typename Book>
Order* front_order(Book& book) {
    if (book.empty()) return nullptr;
    return &book.begin()->second.front();
}

} // namespace

bool OrderBook::add(const Order& order) {
    if (index_.contains(order.id)) return false;

    Level& level = (order.side == Side::Buy) ? bids_[order.price]
                                             : asks_[order.price];
    level.push_back(order);
    index_.emplace(order.id,
                   Locator{order.side, order.price, std::prev(level.end())});
    return true;
}

bool OrderBook::cancel(OrderId id) {
    auto found = index_.find(id);
    if (found == index_.end()) return false;

    const Locator& loc = found->second;
    if (loc.side == Side::Buy) remove_order(bids_, loc.price, loc.it);
    else                       remove_order(asks_, loc.price, loc.it);

    index_.erase(found);
    return true;
}

std::optional<Price> OrderBook::best_bid() const {
    if (bids_.empty()) return std::nullopt;
    return bids_.begin()->first;
}

std::optional<Price> OrderBook::best_ask() const {
    if (asks_.empty()) return std::nullopt;
    return asks_.begin()->first;
}

Quantity OrderBook::volume_at(Side side, Price price) const {
    return side == Side::Buy ? level_volume(bids_, price)
                             : level_volume(asks_, price);
}


Order* OrderBook::best_order(Side side) {
    return side == Side::Buy ? front_order(bids_) : front_order(asks_);
}

template <typename Book>
void OrderBook::pop_front(Book& book) {
    if (book.empty()) return;
    auto level = book.begin();              // the best price level
    Level& orders = level->second;
    index_.erase(orders.front().id);        // forget the order id
    orders.pop_front();                     // remove it from the queue
    if (orders.empty()) book.erase(level);  // no orders left at this price
}

void OrderBook::pop_best(Side side) {
    if (side == Side::Buy) pop_front(bids_);
    else                   pop_front(asks_);
}

} // namespace engine