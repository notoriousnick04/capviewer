#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace capviewer {

// Single-producer/single-consumer ring of trivially copyable values. Capacity is
// rounded up to a power of two by reset(). The producer never overwrites unread
// data: push() reports how much it actually accepted.
template <typename T>
class SpscRing {
public:
    void reset(std::size_t min_capacity) {
        std::size_t capacity = 1;
        while (capacity < min_capacity) {
            capacity <<= 1;
        }
        buffer_.assign(capacity, T{});
        mask_ = capacity - 1;
        head_.store(0, std::memory_order_relaxed);
        tail_.store(0, std::memory_order_relaxed);
    }

    std::size_t capacity() const { return buffer_.size(); }

    std::size_t available() const {
        const std::uint64_t head = head_.load(std::memory_order_acquire);
        const std::uint64_t tail = tail_.load(std::memory_order_relaxed);
        return static_cast<std::size_t>(head - tail);
    }

    // Copies as much of [src, src + count) as fits. Returns the number copied.
    std::size_t push(const T* src, std::size_t count) {
        if (buffer_.empty() || count == 0) {
            return 0;
        }
        const std::uint64_t head = head_.load(std::memory_order_relaxed);
        const std::uint64_t tail = tail_.load(std::memory_order_acquire);
        const std::size_t used = static_cast<std::size_t>(head - tail);
        const std::size_t room = buffer_.size() - used;
        const std::size_t n = count < room ? count : room;
        for (std::size_t i = 0; i < n; ++i) {
            buffer_[static_cast<std::size_t>(head + i) & mask_] = src[i];
        }
        head_.store(head + n, std::memory_order_release);
        return n;
    }

    // Copies up to count values into dst. Returns the number copied; the rest of
    // dst is left untouched.
    std::size_t pop(T* dst, std::size_t count) {
        if (buffer_.empty() || count == 0) {
            return 0;
        }
        const std::uint64_t tail = tail_.load(std::memory_order_relaxed);
        const std::uint64_t head = head_.load(std::memory_order_acquire);
        const std::size_t used = static_cast<std::size_t>(head - tail);
        const std::size_t n = count < used ? count : used;
        for (std::size_t i = 0; i < n; ++i) {
            dst[i] = buffer_[static_cast<std::size_t>(tail + i) & mask_];
        }
        tail_.store(tail + n, std::memory_order_release);
        return n;
    }

    // Discards the oldest count values. Only call from the consumer side.
    void discard(std::size_t count) {
        const std::uint64_t tail = tail_.load(std::memory_order_relaxed);
        const std::uint64_t head = head_.load(std::memory_order_acquire);
        const std::size_t used = static_cast<std::size_t>(head - tail);
        const std::size_t n = count < used ? count : used;
        tail_.store(tail + n, std::memory_order_release);
    }

private:
    std::vector<T> buffer_;
    std::size_t mask_ = 0;
    alignas(64) std::atomic<std::uint64_t> head_{0};  // producer-owned
    alignas(64) std::atomic<std::uint64_t> tail_{0};  // consumer-owned
};

}  // namespace capviewer
