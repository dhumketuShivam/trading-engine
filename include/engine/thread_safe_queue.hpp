#pragma once
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace engine {

template <typename T>
class ThreadSafeQueue {
public:
    // Adds an item. Returns false (and drops it) if the queue is closed.
    bool push(T value) {
        {
            std::lock_guard lock(mutex_);
            if (closed_) return false;
            items_.push_back(std::move(value));
        }
        cv_.notify_one();   // wake the consumer if it is sleeping
        return true;
    }

    // Sleeps until an item is available and returns it.
    // Returns std::nullopt once the queue is closed AND empty.
    std::optional<T> pop() {
        std::unique_lock lock(mutex_);
        cv_.wait(lock, [this] { return !items_.empty() || closed_; });
        if (items_.empty()) return std::nullopt;
        T value = std::move(items_.front());
        items_.pop_front();
        return value;
    }

    // Waits for at least one item, then moves up to `max` items into `out`
    // (replacing its old contents). Returns false once the queue is closed
    // AND empty.
    bool pop_batch(std::vector<T>& out, std::size_t max) {
        std::unique_lock lock(mutex_);
        cv_.wait(lock, [this] { return !items_.empty() || closed_; });
        if (items_.empty()) return false;
        out.clear();
        while (!items_.empty() && out.size() < max) {
            out.push_back(std::move(items_.front()));
            items_.pop_front();
        }
        return true;
    }
    
    // No more pushes accepted. Items already queued can still be popped.
    void close() {
        {
            std::lock_guard lock(mutex_);
            closed_ = true;
        }
        cv_.notify_all();
    }

private:
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<T> items_;
    bool closed_ = false;
};

} // namespace engine