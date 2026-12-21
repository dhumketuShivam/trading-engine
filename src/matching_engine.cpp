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

void MatchingEngine::submit(Order order, std::vector<Trade>& trades) {
    trades.clear();

    if (order.quantity == 0 || book_.contains(order.id)) {
        bus_.publish(OrderRejected{order.id});
        return;
    }
    bus_.publish(OrderAccepted{order});

    const bool incoming_is_buy = (order.side == Side::Buy);
    const Side opposite = incoming_is_buy ? Side::Sell : Side::Buy;

    while (!order.is_filled()) {
        Order* resting = book_.best_order(opposite);
        if (resting == nullptr || !crosses(order, *resting)) break;

        const Quantity qty = std::min(order.remaining(), resting->remaining());

        const Trade trade{
            .buy_order_id  = incoming_is_buy ? order.id : resting->id,
            .sell_order_id = incoming_is_buy ? resting->id : order.id,
            .price         = resting->price,   // resting order's price
            .quantity      = qty};
        trades.push_back(trade);
        bus_.publish(TradeExecuted{trade});

        order.fill(qty);
        resting->fill(qty);
        if (resting->is_filled()) book_.pop_best(opposite);
    }

    if (!order.is_filled()) {
        if (order.type == OrderType::Limit) {
            book_.add(order);                       // rest in the book
        } else {
            bus_.publish(OrderCancelled{order.id}); // market leftover is dropped
        }
    }
}

std::vector<Trade> MatchingEngine::submit(Order order) {
    std::vector<Trade> trades;
    submit(order, trades);
    return trades;
}

bool MatchingEngine::cancel(OrderId id) {
    const bool removed = book_.cancel(id);
    if (removed) bus_.publish(OrderCancelled{id});
    return removed;
}

} // namespace engine