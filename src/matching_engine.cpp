#include "engine/matching_engine.hpp"
#include <algorithm>

namespace engine {

namespace {

// Would the incoming order trade against this resting order?
bool crosses(const Order& incoming, const Order& resting) {
    if (incoming.type == OrderType::Market) return true;
    return incoming.side == Side::Buy ? incoming.price >= resting.price
                                      : incoming.price <= resting.price;
}

} // namespace

std::vector<Trade> MatchingEngine::submit(Order order) {
    std::vector<Trade> trades;
    if (order.quantity == 0 || book_.contains(order.id)) return trades;

    const bool incoming_is_buy = (order.side == Side::Buy);
    const Side opposite = incoming_is_buy ? Side::Sell : Side::Buy;

    while (!order.is_filled()) {
        Order* resting = book_.best_order(opposite);
        if (resting == nullptr || !crosses(order, *resting)) break;

        const Quantity qty = std::min(order.remaining(), resting->remaining());

        trades.push_back(Trade{
            .buy_order_id  = incoming_is_buy ? order.id : resting->id,
            .sell_order_id = incoming_is_buy ? resting->id : order.id,
            .price         = resting->price,   // resting order's price
            .quantity      = qty});

        order.fill(qty);
        resting->fill(qty);
        if (resting->is_filled()) book_.pop_best(opposite);
    }

    // Leftover Limit quantity waits in the book. Leftover Market quantity is dropped.
    if (!order.is_filled() && order.type == OrderType::Limit) {
        book_.add(order);
    }
    return trades;
}

} // namespace engine