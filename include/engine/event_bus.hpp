#pragma once
#include <functional>
#include <utility>
#include <vector>
#include "engine/events.hpp"

namespace engine {

class EventBus {
public:
    using Listener = std::function<void(const Event&)>;

    void subscribe(Listener listener) {
        listeners_.push_back(std::move(listener));
    }

    void publish(const Event& event) const {
        for (const Listener& listener : listeners_) {
            listener(event);
        }
    }

private:
    std::vector<Listener> listeners_;
};

} // namespace engine