#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <type_traits>

namespace f13ld
{

/** Wait-free single-producer / single-consumer ring buffer.
    Producer: message thread. Consumer: audio thread.
    T must be trivially copyable so a push or pop never allocates. */
template <typename T, std::size_t Capacity>
class SpscQueue
{
    static_assert ((Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two");
    static_assert (std::is_trivially_copyable_v<T>, "T must be trivially copyable");

public:
    bool push (const T& value) noexcept
    {
        const auto w = writeIndex.load (std::memory_order_relaxed);
        const auto r = readIndex.load (std::memory_order_acquire);

        if (w - r == Capacity)
            return false; // full

        buffer[w & mask] = value;
        writeIndex.store (w + 1, std::memory_order_release);
        return true;
    }

    bool pop (T& out) noexcept
    {
        const auto r = readIndex.load (std::memory_order_relaxed);
        const auto w = writeIndex.load (std::memory_order_acquire);

        if (r == w)
            return false; // empty

        out = buffer[r & mask];
        readIndex.store (r + 1, std::memory_order_release);
        return true;
    }

    std::size_t size() const noexcept
    {
        return writeIndex.load (std::memory_order_acquire) - readIndex.load (std::memory_order_acquire);
    }

    static constexpr std::size_t capacity() noexcept { return Capacity; }

private:
    static constexpr std::size_t mask = Capacity - 1;

    std::array<T, Capacity> buffer {};
    alignas (64) std::atomic<std::size_t> writeIndex { 0 };
    alignas (64) std::atomic<std::size_t> readIndex { 0 };
};

} // namespace f13ld
