// SPDX-License-Identifier: MIT
//
// `SensorSampleRing`: the bounded, preallocated buffer between "a back end delivered a sample on
// its own thread" and "the UI thread drains a frame's worth" (docs/specs/sensors-v1.md section 7).
//
// It exists because the seam's threading rule (sensor.hpp contract 2) needs somewhere for a sample
// to *go* that is neither a UI call nor an allocation: the hub's sink copies the sample in
// synchronously on the producer thread, and the frame drains it on the UI thread. A ring is the
// smallest structure that does both without a lock in the common case and without ever growing.
//
// **Policy, stated once here and normatively in the spec.**
//
//   * Capacity is fixed at construction (0 is clamped to 1; a ring that holds nothing would
//     silently drop everything, which is the one failure mode this type exists to make visible).
//   * `push` never blocks and never allocates. When the ring is full the *oldest* sample is
//     overwritten and `dropped` increases by one, so the loss is counted rather than hidden and
//     the newest data - the only data a live sensor view cares about - is always the data kept.
//   * Sequence numbers are the caller's (`SensorSample::sequence`, stamped by the producer), and
//     the ring never renumbers: a drain hands samples back with the sequences they arrived with,
//     so a gap in the drained sequences is exactly the dropped count since the last drain. That
//     is how a consumer tells "the sensor went quiet" from "we fell behind".
//   * `drain` removes what it copies out. `peek_latest` does not: it is the latest-value mode's
//     read (spec section 4), and it must work whether or not a stream consumer is also draining.
//   * Threading: one producer thread and one consumer thread, no other pair. The head/tail
//     indices are atomics with acquire/release ordering, so the producer's copy-in happens-before
//     the consumer reads it and vice versa; there is no mutex to contend or to forget. Two
//     producers or two consumers would race the indices, which is a contract violation, not a
//     supported use - the hub has exactly one of each.
//
// No allocation after construction: storage is one fixed vector, `push`/`drain`/`peek_latest`
// move samples in and out by value and touch no heap. A move of a full drain span is the caller's
// span, so draining into a stack buffer at frame time allocates nothing either.
#pragma once

#include "tessera/appfw/sensor.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace tessera::appfw {

class SensorSampleRing {
public:
    // `capacity` samples retained; 0 clamps to 1 (see the header comment). This is the one
    // allocation the ring ever makes, at mount/startup, never per sample.
    explicit SensorSampleRing(std::size_t capacity);

    SensorSampleRing(const SensorSampleRing&) = delete;
    SensorSampleRing& operator=(const SensorSampleRing&) = delete;
    SensorSampleRing(SensorSampleRing&&) = delete;
    SensorSampleRing& operator=(SensorSampleRing&&) = delete;

    // Producer side (the back end's thread, via the hub's sink). Copies `sample` in; when full,
    // overwrites the oldest sample and counts it dropped. Returns the sample's own sequence,
    // which is what the producer stamped, so a caller that does not stamp can read it back here.
    std::uint64_t push(const SensorSample& sample);

    // Consumer side (the UI thread). Copies up to `out.size()` oldest samples into `out` in
    // arrival order and removes them. Returns how many were copied. A span smaller than the
    // backlog leaves the rest queued; an empty span copies nothing.
    std::size_t drain(std::span<SensorSample> out);

    // The newest retained sample, without removing it; `std::nullopt` when empty. This is the
    // latest-value mode's read and the ring's answer to "what is the acceleration right now".
    [[nodiscard]] std::optional<SensorSample> peek_latest() const noexcept;

    // The oldest retained sample, without removing it. Together with `size()` this is what a
    // test (or a gap diagnostic) needs to see the drop horizon.
    [[nodiscard]] std::optional<SensorSample> peek_oldest() const noexcept;

    // Empties the ring without counting the removed samples as dropped: a `clear` is an explicit
    // "discard", and conflating it with overflow would make the drop counter lie about back
    // pressure. Sequences are unaffected (they belong to the producer).
    void clear() noexcept;

    [[nodiscard]] std::size_t size() const noexcept {
        return tail_.load(std::memory_order_acquire) - head_.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool empty() const noexcept {
        return size() == 0;
    }
    [[nodiscard]] std::size_t capacity() const noexcept {
        return storage_.size();
    }
    // Samples overwritten because the ring was full, since construction. Monotonic; the gap
    // between a drained sample's sequence and its successor's is this counter's per-drain twin.
    [[nodiscard]] std::uint64_t dropped() const noexcept {
        return dropped_.load(std::memory_order_relaxed);
    }
    // Every sample ever pushed, retained or not.
    [[nodiscard]] std::uint64_t pushed() const noexcept {
        return pushed_.load(std::memory_order_relaxed);
    }

private:
    std::size_t slot(std::uint64_t index) const noexcept {
        return static_cast<std::size_t>(index % storage_.size());
    }

    std::vector<SensorSample> storage_;
    // Monotonic head/tail (never wrapped at capacity): the slot is `index % capacity`, the count
    // is `tail - head`, and unsigned wrap at 2^64 pushes is not a reachable event. Monotonic
    // indices are what make the drop accounting exact - `dropped` is derivable, not remembered.
    std::atomic<std::uint64_t> head_{0};
    std::atomic<std::uint64_t> tail_{0};
    std::atomic<std::uint64_t> dropped_{0};
    std::atomic<std::uint64_t> pushed_{0};
};

} // namespace tessera::appfw
