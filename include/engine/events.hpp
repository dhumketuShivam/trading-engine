#pragma once
#include <variant>
#include "engine/order.hpp"

namespace engine {

struct OrderAccepted  { Order order; };    // order entered the engine
struct OrderRejected  { OrderId id; };     // empty quantity or duplicate id
struct TradeExecuted  { Trade trade; };    // two orders matched
struct OrderCancelled { OrderId id; };     // removed from the book

// An Event is exactly one of these four things.
using Event = std::variant<OrderAccepted, OrderRejected,
                           TradeExecuted, OrderCancelled>;

} // namespace engine