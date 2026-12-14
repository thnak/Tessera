// SPDX-License-Identifier: MIT
//
// `SpscRing<T>`: a bounded single-producer single-consumer queue with a declared drop policy
// (compute-dataflow section 4.3, ADR-102 decision 2; slice S1). This is the frame handoff
// between two threads - capture to compute, compute to UI - where the producer may be an OS
// callback that must never block (beyond the one bounded case below) and never allocate.
//
// Contract:
//   * exactly one producer thread calls `push` and exactly one consumer thread calls `pop`;
//     the counters may be read from any thread (they are relaxed atomics);
//   * physical storage is the next power of two strictly above the request (minimum 4), the
//     usable window is `physical - 1` (reported by `capacity()`), allocated once at
//     construction - nothing on `push`/`pop` allocates;
//   * `T` must be trivially copyable (checked below): elements move through the slots by copy,
//     so a buffer handle is a small POD name for the payload, never the payload itself;
//   * sequence gaps are the caller's business: elements carry their own stamp (FrameMeta in
//     compute-dataflow section 4.4), so a `DropOldest` skip shows up as a gap in the consumer's
//     stamps, not as anything the ring invents. `dropped_oldest` counts the skips.
//
// Shape: `physical - 1` logically unread elements over `physical` physical slots, the next
// power of two above the request, indexed by `sequence & (physical - 1)`, with three sequence
// counters:
//
//   * `write_seq_`  - next sequence the producer will write (producer stores, release);
//   * `claim_seq_`  - next sequence the consumer may claim. Advanced by the consumer's claim
//                     CAS, and by the producer's DropOldest skip CAS - the same atomic, so a
//                     skip and a claim can never both take the same element;
//   * `done_seq_`   - one past the last element the consumer finished copying (consumer
//                     stores, release; it is the only writer, so a plain store suffices).
//
// Memory-ordering proof. The consumer claims sequence `s` with an acq_rel CAS on `claim_seq_`,
// copies slot `s`, then release-stores `done_seq_ = s+1` (which also fast-forwards past any
// skipped predecessors, and an empty `pop` fast-forwards it to the claim). The producer writes
// sequence `w` into slot `w & (physical-1)`, whose previous occupant is `o = w-physical`.
// The producer may only write when the occupant is provably not being copied:
//
//   * plain path (`w - claim < window` at the producer's acquire load): then `o <= claim-2`,
//     and `done_seq_ >= claim-1` always (the consumer is either idle with `done == claim`, or
//     mid-copy of `claim-1` with `done == claim-1`), so `o < done_seq_`: the occupant's copy
//     finished (or it was skipped and the done counter passed it), ordered by the claim load;
//   * full path (`o == claim-1`): the producer first waits until `done_seq_ > o` or the
//     occupant is one it skipped itself (`skipped_through_`, producer-local knowledge - the
//     claim CAS is exclusive, so a self-skipped occupant was never claimed by the consumer),
//     and only then skips the oldest unclaimed element with the same CAS the consumer claims
//     with. If the consumer's claim CAS wins instead, the loop re-derives the window from the
//     refreshed claim. Every write path therefore reaches the slot only with the occupant
//     provably dead to the consumer, and the slot write is ordered to any later consumer copy
//     by the release store to `write_seq_` pairing with the consumer's acquire load of it.
//     DropNewest/Reject refuse at once on the full path and never wait.
//
// There is no sensor ring in the tree to stay consistent with (the brief for this slice named
// `include/tessera/appfw/sensor_ring.hpp`; it does not exist on this base): when a sensor or
// audio slice lands it should use this ring rather than growing its own, so the drop-policy
// and counter rules stay in one place.

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>
#include <type_traits>
#include <utility>

namespace tessera::appfw {

// What `push` does when the ring already holds `capacity` unread elements (compute-dataflow
// section 4.3). Counted, never silent.
enum class RingDropPolicy : std::uint8_t {
    // Skip the oldest unread element to make room. Live preview/analysis: latency over
    // completeness. The skipped element's slot is left untouched until its sequence wraps.
    DropOldest,
    // Refuse the new element. The producer decides what losing it means.
    DropNewest,
    // Report `RejectedFull` and change nothing; the producer owns its thread and may pause.
    // Never used on an OS capture callback (it would have to block or spin there).
    Reject,
};

// The outcome of one `push`. `DroppedOldest` means this push skipped the oldest unread element
// to make room; under a concurrent claim race it degrades to `Pushed` when the consumer
// claimed that element first (in which case nothing was dropped).
enum class RingPushResult : std::uint8_t {
    Pushed,
    DroppedOldest,
    RejectedFull,
};

struct RingCounters {
    std::uint64_t pushed = 0;
    std::uint64_t popped = 0;
    std::uint64_t dropped_oldest = 0;
    // Elements refused by DropNewest or Reject. One counter, because both policies mean "the
    // new element did not enter the ring"; the policy itself is fixed at construction.
    std::uint64_t dropped_newest = 0;
    std::uint64_t high_water = 0;
};

template<typename T> class SpscRing {
    static_assert(std::is_trivially_copyable_v<T>,
                  "SpscRing<T> copies elements through non-atomic slots; T must be trivially "
                  "copyable (a handle or POD, never an owning type)");

public:
    // Physical storage is the next power of two strictly above `requested_capacity` (minimum
    // 4 slots), so the usable window (`capacity()`, physical minus one) always leaves the
    // slack slot the full/empty discriminator needs. The storage allocation may still throw
    // `bad_alloc`; that is construction-time work, never frame-path work.
    explicit SpscRing(std::size_t requested_capacity = 8,
                      RingDropPolicy policy = RingDropPolicy::DropOldest)
        : policy_(policy),
          physical_(checked_physical(requested_capacity)),
          capacity_(physical_ - 1),
          slots_(std::make_unique<T[]>(physical_)) {}

    SpscRing(const SpscRing&) = delete;
    SpscRing& operator=(const SpscRing&) = delete;
    SpscRing(SpscRing&&) = delete;
    SpscRing& operator=(SpscRing&&) = delete;

    // Producer thread only. Wait-free except the DropOldest full-and-mid-copy wait documented
    // in the header; allocation-free in every policy.
    [[nodiscard]] RingPushResult push(const T& value) noexcept {
        return push_impl(value);
    }
    [[nodiscard]] RingPushResult push(T&& value) noexcept {
        return push_impl(std::move(value));
    }

    // Consumer thread only. False when the ring is empty. A lost claim race (a DropOldest skip
    // or a spurious weak-CAS failure) retries from the fresher `claim_seq_`; each loss consumed
    // a producer action, so the retry loop terminates.
    [[nodiscard]] bool pop(T& out) noexcept {
        for (;;) {
            std::uint64_t claimed = claim_seq_.load(std::memory_order_relaxed);
            const std::uint64_t write = write_seq_.load(std::memory_order_acquire);
            if (claimed >= write) {
                // Nothing unread: every sequence below the claim is dead (copied or skipped),
                // so fast-forward the done counter to the claim. This is what lets a
                // single-threaded DropOldest producer that filled the ring without any pop
                // yet proceed: its occupant wait keys on `done_seq_`, and skipped occupants
                // must not look mid-copy forever. The store is release so a producer that
                // acquires it also acquires the claim advance it summarizes.
                if (done_seq_.load(std::memory_order_relaxed) < claimed) {
                    done_seq_.store(claimed, std::memory_order_release);
                }
                return false;
            }
            // Skip accounting: elements the producer's DropOldest skip retired between
            // `done_seq_` and the claim were never copied, but `done_seq_` must still pass
            // them - the producer's occupant wait keys on it, and a skipped occupant must
            // not look like a forever-mid-copy one. Claiming `claimed` below fast-forwards
            // the done counter past every skipped predecessor in the same release store.
            const std::uint64_t done_at_entry = done_seq_.load(std::memory_order_relaxed);
            (void)done_at_entry;
            if (!claim_seq_.compare_exchange_weak(claimed, claimed + 1, std::memory_order_acq_rel,
                                                  std::memory_order_relaxed)) {
                continue;
            }
            // The claim won: no producer path writes this slot until `done_seq_` passes it
            // (see the header proof), and the element's write happened-before our acquire
            // load of `write_seq_`.
            out = slots_[slot_index(claimed)];
            done_seq_.store(claimed + 1, std::memory_order_release);
            popped_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
    }

    // A diagnostic snapshot: under a concurrent claim race the two loads may straddle a push
    // or pop, so the depth can be briefly stale. Exact when quiescent, which is when a
    // metrics publisher reads it.
    [[nodiscard]] std::size_t depth() const noexcept {
        const std::uint64_t write = write_seq_.load(std::memory_order_relaxed);
        const std::uint64_t claim = claim_seq_.load(std::memory_order_relaxed);
        return write > claim ? static_cast<std::size_t>(write - claim) : 0;
    }
    [[nodiscard]] bool empty() const noexcept {
        return depth() == 0;
    }
    [[nodiscard]] std::size_t capacity() const noexcept {
        return capacity_;
    }
    [[nodiscard]] RingDropPolicy policy() const noexcept {
        return policy_;
    }

    [[nodiscard]] RingCounters counters() const noexcept {
        return RingCounters{
            .pushed = pushed_.load(std::memory_order_relaxed),
            .popped = popped_.load(std::memory_order_relaxed),
            .dropped_oldest = dropped_oldest_.load(std::memory_order_relaxed),
            .dropped_newest = dropped_newest_.load(std::memory_order_relaxed),
            .high_water = high_water_.load(std::memory_order_relaxed),
        };
    }

private:
    // Physical slots are the next power of two strictly greater than the usable window, so
    // indexing is a mask and the window `physical - 1` leaves one slack slot: the slot being
    // written never coincides with a claimed-but-uncopied slot (see the header proof). The
    // usable capacity reported to callers is `physical - 1`, so a request of 8 yields 9 usable
    // slots over 16 physical ones - the power-of-two rule now applies to the storage, and the
    // extra slot is the full/empty discriminator every sequence ring needs.
    [[nodiscard]] static std::size_t checked_physical(std::size_t requested) noexcept {
        std::size_t physical = 4;
        while (physical <= requested) {
            physical <<= 1U;
        }
        return physical;
    }
    [[nodiscard]] std::size_t slot_index(std::uint64_t sequence) const noexcept {
        return static_cast<std::size_t>(sequence & (physical_ - 1));
    }

    // The one bounded wait in the ring: spin (yielding periodically) until the consumer has
    // finished copying the occupant of the slot sequence `write` will reuse. Only reachable
    // on the DropOldest full path with the consumer mid-copy of the oldest element. The
    // consumer contract is that it is live and copying; a dead consumer stalls a DropOldest
    // producer here rather than corrupting a slot, which is the documented trade.
    void wait_occupant_copied(std::uint64_t write) noexcept {
        if (write < physical_) {
            return; // first lap: the slot has no previous occupant
        }
        const std::uint64_t occupant = write - physical_;
        // At the full path the occupant is always below the claim (the window holds
        // `capacity_` elements over `capacity_ + 1` slots), so it is in exactly one of three
        // states, each decidable without guessing: skipped by this producer (`skipped_through_`
        // passed it - the claim CAS is exclusive, so no consumer ever claimed or copies it),
        // copied by the consumer (`done_seq_` passed it), or claimed by the consumer and
        // mid-copy (neither). Only the third waits, bounded by one element copy. A consumer
        // that never pops stalls a DropOldest producer on the third state only after it has
        // claimed the occupant, which is the documented trade; a merely absent consumer
        // never triggers the wait, because every occupant it leaves behind is either yielded
        // by a producer skip or still unread-but-claimed by nobody.
        if (has_skipped_ && occupant <= skipped_through_) {
            return; // skipped by this producer: nobody is copying it
        }
        std::uint32_t spins = 0;
        while (done_seq_.load(std::memory_order_acquire) <= occupant) {
            if (++spins >= 1024U) {
                std::this_thread::yield();
                spins = 0;
            }
        }
    }

    template<typename U> RingPushResult push_impl(U&& value) noexcept {
        const std::uint64_t write = write_seq_.load(std::memory_order_relaxed);
        std::uint64_t claimed = claim_seq_.load(std::memory_order_acquire);
        bool dropped = false;
        for (;;) {
            const std::uint64_t unread = write - claimed;
            if (unread < capacity_) {
                break;
            }
            if (policy_ != RingDropPolicy::DropOldest) {
                dropped_newest_.fetch_add(1, std::memory_order_relaxed);
                return RingPushResult::RejectedFull;
            }
            // Full and DropOldest: wait until the occupant of the slot this write reuses
            // is provably dead to the consumer (copied or skipped - `done_seq_` passes both;
            // see `wait_occupant_copied`), then skip the oldest unclaimed element with the
            // same CAS the consumer claims with. If the consumer wins that CAS, the loop
            // re-derives the window from the refreshed claim and degrades to a plain push
            // (the wait is rechecked on every pass, so the slot is never written under an
            // in-progress copy). Waiting before the CAS, not after, is the point: a claim
            // landing between the skip and the wait would otherwise re-open the mid-copy
            // window this wait exists to close.
            wait_occupant_copied(write);
            const bool skipped = claim_seq_.compare_exchange_weak(
                claimed, claimed + 1, std::memory_order_acq_rel, std::memory_order_relaxed);
            if (skipped) {
                dropped_oldest_.fetch_add(1, std::memory_order_relaxed);
                skipped_through_ = claimed;
                has_skipped_ = true;
                claimed = claimed + 1;
                dropped = true;
                break;
            }
            // CAS lost (the consumer moved the claim, or a spurious weak failure refreshed
            // `claimed`): loop and re-derive the window from the fresh claim.
        }
        slots_[slot_index(write)] = value;
        write_seq_.store(write + 1, std::memory_order_release);
        pushed_.fetch_add(1, std::memory_order_relaxed);
        update_high_water(write + 1 - claimed);
        return dropped ? RingPushResult::DroppedOldest : RingPushResult::Pushed;
    }

    void update_high_water(std::uint64_t depth) noexcept {
        std::uint64_t observed = high_water_.load(std::memory_order_relaxed);
        while (depth > observed &&
               !high_water_.compare_exchange_weak(observed, depth, std::memory_order_relaxed,
                                                  std::memory_order_relaxed)) {
        }
    }

    RingDropPolicy policy_;
    // Producer thread only: highest sequence this producer skipped itself. Plain
    // (non-atomic) because only `push` touches it.
    std::uint64_t skipped_through_ = 0;
    bool has_skipped_ = false;
    std::size_t physical_;
    std::size_t capacity_;
    std::unique_ptr<T[]> slots_;

    // Sequence counters live on their own cache lines: the producer hammers `write_seq_` and
    // the consumer hammers `claim_seq_`/`done_seq_`, and sharing a line would ping-pong
    // between cores for no reason.
    alignas(64) std::atomic<std::uint64_t> write_seq_{0};
    alignas(64) std::atomic<std::uint64_t> claim_seq_{0};
    alignas(64) std::atomic<std::uint64_t> done_seq_{0};
    alignas(64) std::atomic<std::uint64_t> pushed_{0};
    std::atomic<std::uint64_t> popped_{0};
    std::atomic<std::uint64_t> dropped_oldest_{0};
    std::atomic<std::uint64_t> dropped_newest_{0};
    std::atomic<std::uint64_t> high_water_{0};
};

} // namespace tessera::appfw
