#include <cstdio>
#include <iostream>
#include <string>
#include <variant>
#include "engine/matching_engine.hpp"

using namespace engine;

static std::string rupees(Price p) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%lld.%02lld",
                  static_cast<long long>(p / 100),
                  static_cast<long long>(p % 100));
    return buf;
}

static void print_event(const Event& event) {
    if (const auto* e = std::get_if<OrderAccepted>(&event)) {
        std::cout << "ACCEPTED   order #" << e->order.id << ' '
                  << (e->order.side == Side::Buy ? "BUY " : "SELL ")
                  << e->order.quantity << " @ " << rupees(e->order.price) << '\n';
    } else if (const auto* e = std::get_if<OrderRejected>(&event)) {
        std::cout << "REJECTED   order #" << e->id << '\n';
    } else if (const auto* e = std::get_if<TradeExecuted>(&event)) {
        std::cout << "TRADE      buyer #" << e->trade.buy_order_id
                  << " seller #" << e->trade.sell_order_id << "  "
                  << e->trade.quantity << " @ " << rupees(e->trade.price) << '\n';
    } else if (const auto* e = std::get_if<OrderCancelled>(&event)) {
        std::cout << "CANCELLED  order #" << e->id << '\n';
    }
}

static Order limit(OrderId id, Side side, Price price, Quantity qty) {
    return Order{.id = id, .side = side, .type = OrderType::Limit,
                 .price = price, .quantity = qty};
}

int main() {
    MatchingEngine engine;
    engine.events().subscribe(print_event);

    engine.submit(limit(1, Side::Sell, 155000, 10));
    engine.submit(limit(2, Side::Sell, 155100, 10));
    engine.submit(limit(3, Side::Buy,  155200, 15));
    engine.cancel(2);
}