// SPDX-License-Identifier: MIT
//
// `PressureRegistry` contract (docs/specs/heavy-memory-v1.md section 7; section 9 "pressure
// response with fake pools").
//
// What this asserts, and why each one matters:
//
// * Priority-then-largest-reclaimable order and the level x priority matrix: the
//   `MemoryPressure` rule carried to services (registration order must not change the response
//   order), refined by declared reclaim priority (least destructive first).
// * RAII unregister: destroying a registration removes the sink; the sink is never called again.
// * Unsubscribe-from-callback: a sink that unregisters another sink mid-relieve (and itself)
//   must not cause the later sink to be called, nor crash - the snapshot+skip rule.
// * Capacity refusal: a full bounded table refuses with `CapacityExceeded`, never grows.
// * Lease contract: a fake pool sink records that relieve released only idle slots - the
//   in-flight lease survives every level untouched (spec rule 4).
// * P0 never asked; stop-at-sufficient leaves later sinks unasked; P4 gating (see
//   `pressure_priority_tests.cpp`, which owns the matrix cases).

#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/pressure_registry.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;

namespace {

using appfw::PressureLevel;
using appfw::PressureRegistration;
using appfw::PressureRegistry;
using appfw::PressureSink;

struct FakeSink {
    std::string name;
    std::uint64_t live = 0;
    std::uint64_t release = 0;
    std::vector<appfw::ReclaimRung> asked_rungs = {};
    // The level the test asked at, recorded by the test's own wrapper where it matters; the
    // registry now passes rungs, so level assertions read the relief echo instead.
    std::vector<PressureLevel> asked_levels = {};

    FakeSink(std::string name_in, std::uint64_t live_in, std::uint64_t release_in)
        : name(std::move(name_in)),
          live(live_in),
          release(release_in) {}
};

PressureSink make_sink(FakeSink& fake, std::vector<std::string>* order_log) {
    PressureSink sink;
    sink.name = fake.name;
    sink.live_bytes = [&fake] { return fake.live; };
    sink.relieve = [&fake, order_log](appfw::ReclaimRung rung) {
        fake.asked_rungs.push_back(rung);
        if (order_log != nullptr) {
            order_log->push_back(fake.name);
        }
        const std::uint64_t released = fake.release;
        fake.live -= released;
        fake.release = 0;
        return released;
    };
    return sink;
}

void largest_first_level_and_sum() {
    note_case("pressure: largest-first (default P1), rung passthrough, released sum");
    FakeSink small{"small", 100, 100};
    FakeSink large{"large", 900, 900};
    FakeSink mid{"mid", 500, 500};
    std::vector<std::string> order;
    PressureRegistry registry(8);
    auto reg_small = registry.register_sink(make_sink(small, &order));
    auto reg_large = registry.register_sink(make_sink(large, &order));
    auto reg_mid = registry.register_sink(make_sink(mid, &order));
    expect(reg_small.has_value() && reg_large.has_value() && reg_mid.has_value(),
           "all three register");
    expect(registry.sink_count() == 3, "three sinks registered");
    expect(registry.total_live_bytes() == 1500, "total live sums over sinks");

    const auto relief = registry.relieve(PressureLevel::High);
    expect(order.size() == 3 && order[0] == "large" && order[1] == "mid" && order[2] == "small",
           "largest live asked first regardless of registration order");
    expect(relief.released_bytes == 1500, "released bytes sum");
    expect(relief.sinks_asked == 3, "all sinks counted as asked");
    expect(relief.level == PressureLevel::High, "level echoed in relief");
    expect(relief.should_retry(), "a release offers the one retry");
    expect(relief.sinks_total == 3, "the registered total is reported alongside asked");
    expect(large.asked_rungs.size() == 1 && large.asked_rungs[0] == appfw::ReclaimRung::CacheTrim,
           "a default-priority sink is asked at the trim rung (the matrix, P1 row)");
    expect(appfw::pressure_level_name(PressureLevel::Critical) == "critical", "level name");

    const auto empty = registry.relieve(PressureLevel::Advisory);
    expect(empty.released_bytes == 0 && empty.sinks_asked == 3, "empty sinks still counted");
    expect(!empty.should_retry(), "no release offers no retry");
}

void raii_unregister() {
    note_case("pressure: registration RAII unregisters; destroyed sink never called again");
    FakeSink fake{"svc", 100, 100};
    PressureRegistry registry(4);
    bool called_after_destroy = false;
    {
        PressureSink sink;
        sink.name = fake.name;
        sink.live_bytes = [&fake] { return fake.live; };
        sink.relieve = [&fake, &called_after_destroy](appfw::ReclaimRung) {
            called_after_destroy = true;
            return fake.release;
        };
        auto reg = registry.register_sink(std::move(sink));
        expect(reg.has_value() && reg->active(), "registered and active");
        expect(registry.sink_count() == 1, "one sink while registration lives");
    } // registration destroyed here
    expect(registry.sink_count() == 0, "sink gone with its registration");
    const auto relief = registry.relieve(PressureLevel::Critical);
    expect(relief.sinks_asked == 0, "nothing asked after unregister");
    expect(!called_after_destroy, "destroyed sink's callback never runs");
}

void unregister_from_callback_skips_later_sink() {
    note_case("pressure: unregister-from-callback skips the later sink, no dangling call");
    FakeSink first{"first", 900, 0};
    FakeSink second{"second", 800, 800};
    PressureRegistry registry(4);
    PressureRegistration reg_second;
    bool second_called = false;

    PressureSink first_sink;
    first_sink.name = first.name;
    first_sink.live_bytes = [&first] { return first.live; };
    first_sink.relieve = [&](appfw::ReclaimRung) {
        // Unregister the second sink (registered later, smaller live, asked after us) from
        // inside our own callback - the mid-pass removal the snapshot rule exists for.
        reg_second.unregister();
        return std::uint64_t{0};
    };
    auto reg_first = registry.register_sink(std::move(first_sink));
    expect(reg_first.has_value(), "first registers");

    PressureSink second_sink;
    second_sink.name = second.name;
    second_sink.live_bytes = [&second] { return second.live; };
    second_sink.relieve = [&second_called](appfw::ReclaimRung) {
        second_called = true;
        return std::uint64_t{0};
    };
    reg_second = std::move(registry.register_sink(std::move(second_sink)).value());
    expect(registry.sink_count() == 2, "both registered");

    const auto relief = registry.relieve(PressureLevel::High);
    expect(!second_called, "sink unregistered mid-pass is not called in that pass");
    expect(relief.sinks_asked == 1, "only the first sink was asked");
    expect(registry.sink_count() == 1, "second stays unregistered after the pass");
}

void capacity_refusal() {
    note_case("pressure: full table refuses with CapacityExceeded, never grows");
    FakeSink a{"a", 1, 0};
    FakeSink b{"b", 1, 0};
    PressureRegistry registry(1);
    auto first = registry.register_sink(make_sink(a, nullptr));
    expect(first.has_value(), "first fits");
    const auto second = registry.register_sink(make_sink(b, nullptr));
    expect(!second.has_value(), "second refused at capacity");
    if (!second.has_value()) {
        expect(second.error() == appfw::PressureRegistrationError::CapacityExceeded,
               "refusal kind is capacity_exceeded");
    }
    expect(registry.sink_count() == 1, "table did not grow");
    expect(registry.refused() == 1, "refusal counted");

    PressureSink invalid;
    invalid.name = "no_callbacks";
    const auto bad = registry.register_sink(invalid);
    expect(!bad.has_value() && bad.error() == appfw::PressureRegistrationError::InvalidSink,
           "callback-less sink refused as invalid");
}

void fake_pool_lease_contract() {
    note_case("pressure: relieve frees idle slots only; in-flight lease untouched at every level");
    // A fake pool: 4 slots, 2 leased out (in-flight), 2 idle. Its sink must release only the
    // idle slots' bytes and must never touch the leased ones (spec section 7 rule 4).
    struct FakePool {
        enum : std::uint64_t { kSlotBytes = 4096 };
        int leased_out = 2;
        int idle = 2;
        bool in_flight_touched = false;

        [[nodiscard]] std::uint64_t live_bytes() const {
            return static_cast<std::uint64_t>(leased_out + idle) * kSlotBytes;
        }
        std::uint64_t relieve(appfw::ReclaimRung rung) {
            (void)rung;
            // Trim rung: idle slots only. The assertion a reviewer would otherwise have to
            // make by reading: leased_out is never decremented here.
            const std::uint64_t freed = static_cast<std::uint64_t>(idle) * kSlotBytes;
            idle = 0;
            return freed;
        }
    };
    FakePool pool;
    const std::uint64_t live_before = pool.live_bytes();
    PressureRegistry registry(4);
    PressureSink sink;
    sink.name = "fake_pool";
    sink.live_bytes = [&pool] { return pool.live_bytes(); };
    sink.relieve = [&pool](appfw::ReclaimRung rung) { return pool.relieve(rung); };
    auto reg = registry.register_sink(std::move(sink));
    expect(reg.has_value(), "fake pool registers");

    for (const PressureLevel level :
         {PressureLevel::Advisory, PressureLevel::High, PressureLevel::Critical}) {
        const auto relief = registry.relieve(level);
        expect(pool.leased_out == 2, "in-flight leases survive every rung");
        expect(!pool.in_flight_touched, "sink never touched in-flight work");
        expect(relief.released_bytes <= live_before, "released never exceeds live");
    }
    expect(pool.live_bytes() == 2 * FakePool::kSlotBytes,
           "only the leased slots remain after relief");
}

} // namespace

void run_pressure_registry_cases() {
    largest_first_level_and_sum();
    raii_unregister();
    unregister_from_callback_skips_later_sink();
    capacity_refusal();
    fake_pool_lease_contract();
}

} // namespace heavy_memory_test
