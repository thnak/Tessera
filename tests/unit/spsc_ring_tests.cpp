// SPDX-License-Identifier: MIT
//
// `SpscRing<T>` (compute-dataflow section 4.3): wrap-around order, all three drop policies with
// exact counters, capacity rounding, and a bounded two-thread stress whose every pop is checked
// against the producer's sequence (the stamped-element gap rule of section 4.4).

#include "compute_primitives_test_support.hpp"
#include "tessera/appfw/spsc_ring.hpp"

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace compute_test {

namespace {

using tessera::appfw::RingDropPolicy;
using tessera::appfw::RingPushResult;
using tessera::appfw::SpscRing;

struct Stamped {
    std::uint64_t sequence = 0;
    std::uint64_t payload = 0;
};

bool expect_counters(const SpscRing<Stamped>& ring, const char* what, std::uint64_t pushed,
                     std::uint64_t popped, std::uint64_t dropped_oldest,
                     std::uint64_t dropped_newest, std::uint64_t high_water) {
    const auto counters = ring.counters();
    const bool ok = counters.pushed == pushed && counters.popped == popped &&
                    counters.dropped_oldest == dropped_oldest &&
                    counters.dropped_newest == dropped_newest && counters.high_water == high_water;
    return expect(ok, what);
}

bool capacity_rounds_up() {
    bool ok = true;
    ok = expect(SpscRing<int>(0).capacity() == 3,
                "capacity 0 yields window 3 over 4 physical slots");
    ok = expect(SpscRing<int>(1).capacity() == 3, "capacity 1 yields window 3") && ok;
    ok = expect(SpscRing<int>(3).capacity() == 3, "capacity 3 fits the 4-slot window") && ok;
    ok = expect(SpscRing<int>(8).capacity() == 15, "capacity 8 rounds physical to 16, window 15") &&
         ok;
    ok = expect(SpscRing<int>(9).capacity() == 15, "capacity 9 takes the 16-slot window") && ok;
    return ok;
}

bool fifo_order_and_wrap() {
    SpscRing<Stamped> ring(4, RingDropPolicy::Reject);
    bool ok = true;
    // Two full laps through the physical slots, interleaving pops so no policy fires.
    for (std::uint64_t round = 0; round < 3; ++round) {
        for (std::uint64_t i = 0; i < 4; ++i) {
            const std::uint64_t seq = round * 4 + i;
            ok = expect(ring.push(Stamped{seq, seq * 10}) == RingPushResult::Pushed,
                        "push into a non-full ring succeeds") &&
                 ok;
        }
        ok = expect(ring.depth() == 4, "depth is the number of unread elements") && ok;
        for (std::uint64_t i = 0; i < 4; ++i) {
            Stamped value{};
            const std::uint64_t seq = round * 4 + i;
            ok = expect(ring.pop(value) && value.sequence == seq && value.payload == seq * 10,
                        "FIFO order across slot wrap a single push/pop lap at a time") &&
                 ok;
        }
    }
    Stamped value{};
    ok = expect(!ring.pop(value), "pop on an empty ring is false") && ok;
    ok = expect(ring.empty() && ring.depth() == 0, "empty ring reports depth 0") && ok;
    ok = expect_counters(ring, "counters after three clean laps", 12, 12, 0, 0, 4) && ok;
    return ok;
}

bool drop_newest_refuses_and_counts() {
    SpscRing<Stamped> ring(2, RingDropPolicy::DropNewest);
    bool ok = true;
    ok = expect(ring.push(Stamped{0, 0}) == RingPushResult::Pushed, "first push lands") && ok;
    ok = expect(ring.push(Stamped{1, 1}) == RingPushResult::Pushed, "second push lands") && ok;
    ok = expect(ring.push(Stamped{2, 2}) == RingPushResult::Pushed,
                "third push fills the window (3)") &&
         ok;
    ok = expect(ring.push(Stamped{3, 3}) == RingPushResult::RejectedFull,
                "DropNewest refuses past the window") &&
         ok;
    ok = expect(ring.push(Stamped{4, 4}) == RingPushResult::RejectedFull,
                "and refuses the next the same way") &&
         ok;
    ok = expect_counters(ring, "DropNewest counters: two refused, high water 3", 3, 0, 0, 2, 3) &&
         ok;
    Stamped value{};
    ok = expect(ring.pop(value) && value.sequence == 0, "oldest element survives a refusal") && ok;
    ok = expect(ring.pop(value) && value.sequence == 1, "second element survives too") && ok;
    ok = expect(ring.pop(value) && value.sequence == 2, "third element survives too") && ok;
    ok = expect(!ring.pop(value), "nothing else entered the ring") && ok;
    return ok;
}

bool reject_policy_reports_full_without_touching_slots() {
    SpscRing<Stamped> ring(2, RingDropPolicy::Reject);
    bool ok = true;
    ok = expect(ring.push(Stamped{7, 70}) == RingPushResult::Pushed, "push 7") && ok;
    ok = expect(ring.push(Stamped{8, 80}) == RingPushResult::Pushed, "push 8") && ok;
    ok = expect(ring.push(Stamped{9, 90}) == RingPushResult::Pushed, "push 9 fills the window") &&
         ok;
    ok = expect(ring.push(Stamped{10, 100}) == RingPushResult::RejectedFull,
                "Reject reports full instead of dropping anything") &&
         ok;
    Stamped value{};
    ok = expect(ring.pop(value) && value.sequence == 7, "slot order intact after a reject") && ok;
    ok = expect(ring.pop(value) && value.sequence == 8, "second slot intact too") && ok;
    ok = expect(ring.pop(value) && value.sequence == 9, "third slot intact too") && ok;
    ok = expect_counters(ring, "Reject counts the refusal as dropped_newest", 3, 3, 0, 1, 3) && ok;
    return ok;
}

bool drop_oldest_skips_oldest_and_counts() {
    SpscRing<Stamped> ring(2, RingDropPolicy::DropOldest);
    bool ok = true;
    ok = expect(ring.push(Stamped{0, 0}) == RingPushResult::Pushed, "push 0") && ok;
    ok = expect(ring.push(Stamped{1, 1}) == RingPushResult::Pushed, "push 1") && ok;
    ok =
        expect(ring.push(Stamped{2, 2}) == RingPushResult::Pushed, "push 2 fills the window") && ok;
    ok = expect(ring.push(Stamped{3, 3}) == RingPushResult::DroppedOldest,
                "a fourth push skips the oldest element and lands") &&
         ok;
    ok = expect(ring.push(Stamped{4, 4}) == RingPushResult::DroppedOldest,
                "and the next one skips the new oldest") &&
         ok;
    ok =
        expect_counters(ring, "two skips counted, high water stays at the window", 5, 0, 2, 0, 3) &&
        ok;
    Stamped value{};
    ok = expect(ring.pop(value) && value.sequence == 2,
                "the consumer sees the gap: sequence 2 first, 0 and 1 are gone") &&
         ok;
    ok = expect(ring.pop(value) && value.sequence == 3, "then sequence 3") && ok;
    ok = expect(ring.pop(value) && value.sequence == 4, "then sequence 4") && ok;
    ok = expect(!ring.pop(value), "the ring is drained") && ok;
    ok = expect_counters(ring, "final counters after the drain", 5, 3, 2, 0, 3) && ok;
    return ok;
}

bool drop_oldest_waits_for_midcopy_then_skips() {
    // The mid-copy wait is exercised concurrently below; here the quiescent shape pins the
    // through-the-ring behavior of a full DropOldest ring (window 7 over 8 physical slots)
    // with a longer run.
    SpscRing<Stamped> ring(4, RingDropPolicy::DropOldest);
    bool ok = true;
    for (std::uint64_t seq = 0; seq < 10; ++seq) {
        const RingPushResult result = ring.push(Stamped{seq, seq});
        const RingPushResult wanted =
            seq < 7 ? RingPushResult::Pushed : RingPushResult::DroppedOldest;
        ok = expect(result == wanted, "first seven pushes land, the rest skip") && ok;
    }
    ok = expect_counters(ring, "three skips over ten pushes into window 7", 10, 0, 3, 0, 7) && ok;
    for (std::uint64_t seq = 3; seq < 10; ++seq) {
        Stamped value{};
        ok = expect(ring.pop(value) && value.sequence == seq,
                    "survivors are the newest seven, in order") &&
             ok;
    }
    return ok;
}

// Bounded SPSC stress: one producer thread pushes a fixed-seed sequence of stamped elements
// into a DropOldest ring at its policy; the consumer (this thread) pops until the producer
// reports done and the ring drains. Every popped element's stamp must be strictly increasing
// and its payload must match its stamp - a torn or reordered slot fails loudly. Pure
// DropOldest (frames): gaps are allowed and counted, never backward.
bool concurrent_drop_oldest_stress() {
    constexpr std::uint64_t kElements = 200000;
    SpscRing<Stamped> ring(16, RingDropPolicy::DropOldest);
    std::atomic<bool> producer_done{false};
    std::thread producer([&ring, &producer_done] {
        for (std::uint64_t seq = 0; seq < kElements; ++seq) {
            (void)ring.push(Stamped{seq, seq * 3 + 1});
        }
        producer_done.store(true, std::memory_order_seq_cst);
    });

    bool ok = true;
    std::uint64_t last_sequence = 0;
    bool have_last = false;
    std::uint64_t popped = 0;
    Stamped value{};
    for (;;) {
        // Read the flag before the pop: an empty pop ends the drain only if the producer had
        // already finished, else it may push the rest between that pop and the check.
        const bool finished = producer_done.load(std::memory_order_seq_cst);
        if (ring.pop(value)) {
            ok = expect(value.payload == value.sequence * 3 + 1,
                        "payload matches its stamp: no torn slot under concurrency") &&
                 ok;
            ok = expect(!have_last || value.sequence > last_sequence,
                        "stamps strictly increase across pops") &&
                 ok;
            last_sequence = value.sequence;
            have_last = true;
            ++popped;
            continue;
        }
        if (finished) {
            break;
        }
    }
    producer.join();

    const auto counters = ring.counters();
    ok = expect(counters.pushed == kElements, "every push landed (DropOldest never refuses)") && ok;
    ok = expect(counters.popped == popped, "popped counter equals the loop's own count") && ok;
    ok = expect(counters.dropped_oldest + popped == kElements,
                "pushed == popped + dropped_oldest: nothing vanished uncounted") &&
         ok;
    ok = expect(counters.high_water <= ring.capacity(), "high water never exceeds capacity") && ok;
    ok = expect(ring.depth() == 0, "ring drained at the end") && ok;
    return ok;
}

// Same shape with DropNewest: refusals are counted, survivors keep order and payload integrity.
bool concurrent_drop_newest_stress() {
    constexpr std::uint64_t kElements = 100000;
    SpscRing<Stamped> ring(8, RingDropPolicy::DropNewest);
    std::atomic<bool> producer_done{false};
    std::thread producer([&ring, &producer_done] {
        for (std::uint64_t seq = 0; seq < kElements; ++seq) {
            (void)ring.push(Stamped{seq, seq * 5 + 2});
        }
        producer_done.store(true, std::memory_order_seq_cst);
    });

    bool ok = true;
    std::uint64_t last_sequence = 0;
    bool have_last = false;
    std::uint64_t popped = 0;
    Stamped value{};
    for (;;) {
        const bool finished = producer_done.load(std::memory_order_seq_cst);
        if (ring.pop(value)) {
            ok = expect(value.payload == value.sequence * 5 + 2,
                        "payload matches its stamp under DropNewest") &&
                 ok;
            ok = expect(!have_last || value.sequence > last_sequence,
                        "stamps strictly increase under DropNewest") &&
                 ok;
            last_sequence = value.sequence;
            have_last = true;
            ++popped;
            continue;
        }
        if (finished) {
            break;
        }
    }
    producer.join();

    const auto counters = ring.counters();
    ok = expect(counters.pushed + counters.dropped_newest == kElements,
                "pushed + refused == attempted: every attempt accounted") &&
         ok;
    ok = expect(ring.depth() == 0 && popped == counters.pushed, "every entered element popped") &&
         ok;
    ok = expect(counters.popped == popped && counters.dropped_oldest == 0,
                "DropNewest never drops an entered element") &&
         ok;
    ok = expect(counters.high_water <= ring.capacity(), "high water within capacity") && ok;
    return ok;
}

} // namespace

int run_spsc_ring_tests() {
    int local_failures = failures;
    bool ok = capacity_rounds_up();
    ok = expect(fifo_order_and_wrap(), "FIFO order across wrap") && ok;
    ok = expect(drop_newest_refuses_and_counts(), "DropNewest refuses and counts") && ok;
    ok = expect(reject_policy_reports_full_without_touching_slots(),
                "Reject reports without touching") &&
         ok;
    ok = expect(drop_oldest_skips_oldest_and_counts(), "DropOldest skips and counts") && ok;
    ok = expect(drop_oldest_waits_for_midcopy_then_skips(), "DropOldest long run") && ok;
    ok = expect(concurrent_drop_oldest_stress(), "concurrent DropOldest stress") && ok;
    ok = expect(concurrent_drop_newest_stress(), "concurrent DropNewest stress") && ok;
    (void)local_failures;
    return ok ? 0 : 1;
}

} // namespace compute_test
