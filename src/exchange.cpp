#include "engine/exchange.hpp"

namespace engine {

Exchange::Exchange(const std::vector<std::string>& symbols) {
    for (const std::string& symbol : symbols) {
        engines_.emplace(symbol, std::make_unique<AsyncEngine>());
    }
}

void Exchange::subscribe(Listener listener) {
    for (auto& entry : engines_) {
        const std::string symbol = entry.first;
        // Wrap the listener so it also receives the symbol name.
        entry.second->events().subscribe(
            [symbol, listener](const Event& event) { listener(symbol, event); });
    }
}

void Exchange::start() {
    for (auto& entry : engines_) entry.second->start();
}

void Exchange::stop() {
    for (auto& entry : engines_) entry.second->stop();
}

bool Exchange::submit(const std::string& symbol, Order order) {
    auto found = engines_.find(symbol);
    if (found == engines_.end()) return false;
    found->second->submit(order);
    return true;
}

bool Exchange::cancel(const std::string& symbol, OrderId id) {
    auto found = engines_.find(symbol);
    if (found == engines_.end()) return false;
    found->second->cancel(id);
    return true;
}

const OrderBook* Exchange::book(const std::string& symbol) const {
    auto found = engines_.find(symbol);
    if (found == engines_.end()) return nullptr;
    return &found->second->book();
}

} // namespace engine