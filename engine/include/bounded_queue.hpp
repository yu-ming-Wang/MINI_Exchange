#pragma once
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>

// Bounded MPMC baseline: serialized operations, deliberately NOT lock-free.
template <typename T, std::size_t Size>
class BoundedQueue {
    static_assert(Size > 0);
public:
    bool push(const T& value) {
        std::lock_guard<std::mutex> guard(mutex_);
        if (closed_ || count_ == Size) return false;
        slots_[head_] = value;
        head_ = (head_ + 1) % Size;
        ++count_;
        return true;
    }
    std::optional<T> pop() {
        std::lock_guard<std::mutex> guard(mutex_);
        if (count_ == 0) return std::nullopt;
        T result = slots_[tail_];
        tail_ = (tail_ + 1) % Size;
        --count_;
        return result;
    }
    bool empty() const {
        std::lock_guard<std::mutex> guard(mutex_);
        return count_ == 0;
    }
    bool full() const {
        std::lock_guard<std::mutex> guard(mutex_);
        return count_ == Size;
    }
    void close() {
        std::lock_guard<std::mutex> guard(mutex_);
        closed_ = true;
    }
    bool closed() const {
        std::lock_guard<std::mutex> guard(mutex_);
        return closed_;
    }
private:
    // One allocation at construction; no per-operation slot allocation.
    // Heap storage also keeps large queue objects off the caller's stack.
    std::unique_ptr<T[]> slots_ = std::make_unique<T[]>(Size);
    std::size_t head_ = 0, tail_ = 0, count_ = 0;
    bool closed_ = false;
    mutable std::mutex mutex_;
};
