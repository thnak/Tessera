// SPDX-License-Identifier: MIT

#include "tessera/appfw/sensor_ring.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace tessera::appfw {

SensorSampleRing::SensorSampleRing(std::size_t capacity)
    : storage_(capacity == 0 ? 1 : capacity) {}

std::uint64_t SensorSampleRing::push(const SensorSample& sample) {
    const std::uint64_t tail = tail_.load(std::memory_order_relaxed);
    const std::uint64_t head = head_.load(std::memory_order_acquire);
    if (tail - head >= storage_.size()) {
        // Full: the oldest sample is overwritten. Advance the head first so the consumer either
        // sees the old window minus its front or the new window, never a torn one; the drop is
        // counted, never hidden.
        head_.store(tail - storage_.size() + 1, std::memory_order_release);
        dropped_.fetch_add(1, std::memory_order_relaxed);
    }
    storage_[slot(tail)] = sample;
    // Release so the copy-in happens-before a consumer's acquire load of the tail.
    tail_.store(tail + 1, std::memory_order_release);
    pushed_.fetch_add(1, std::memory_order_relaxed);
    return sample.sequence;
}

std::size_t SensorSampleRing::drain(std::span<SensorSample> out) {
    if (out.empty()) {
        return 0;
    }
    std::uint64_t head = head_.load(std::memory_order_acquire);
    const std::uint64_t tail = tail_.load(std::memory_order_acquire);
    const std::size_t available = static_cast<std::size_t>(tail - head);
    const std::size_t count = std::min(available, out.size());
    if (count == 0) {
        return 0;
    }
    for (std::size_t index = 0; index < count; ++index) {
        out[index] = storage_[slot(head + index)];
    }
    // Release so the consumer's reads happen-before the producer reuses these slots.
    head_.store(head + count, std::memory_order_release);
    return count;
}

std::optional<SensorSample> SensorSampleRing::peek_latest() const noexcept {
    const std::uint64_t tail = tail_.load(std::memory_order_acquire);
    const std::uint64_t head = head_.load(std::memory_order_acquire);
    if (tail == head) {
        return std::nullopt;
    }
    return storage_[slot(tail - 1)];
}

std::optional<SensorSample> SensorSampleRing::peek_oldest() const noexcept {
    const std::uint64_t tail = tail_.load(std::memory_order_acquire);
    const std::uint64_t head = head_.load(std::memory_order_acquire);
    if (tail == head) {
        return std::nullopt;
    }
    return storage_[slot(head)];
}

void SensorSampleRing::clear() noexcept {
    const std::uint64_t tail = tail_.load(std::memory_order_relaxed);
    head_.store(tail, std::memory_order_release);
}

} // namespace tessera::appfw
