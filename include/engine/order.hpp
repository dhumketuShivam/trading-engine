#pragma once
#include <cassert>
#include <cstdint>

namespace engine {

using OrderId  = std::uint64_t;
using Price    = std::int64_t;   // in paise: Rs 1550.25 -> 155025
using Quantity = std::uint32_t;

enum class Side : std::uint8_t { Buy, Sell };
enum class OrderType : std::uint8_t { Limit, Market };

struct Order {
    OrderId   id{};
    Side      side{};
    OrderType type{};
    Price     price{};     // ignored for Market orders
    Quantity  quantity{};  // original size
    Quantity  filled{};    // how much has traded so far

    Quantity remaining() const { return quantity - filled; }
    bool is_filled() const { return filled == quantity; }

    void fill(Quantity qty) {
        assert(qty <= remaining() && "cannot fill more than remaining");
        filled += qty;
    }
};

struct Trade {
    OrderId  buy_order_id{};
    OrderId  sell_order_id{};
    Price    price{};
    Quantity quantity{};
};

} // namespace engine