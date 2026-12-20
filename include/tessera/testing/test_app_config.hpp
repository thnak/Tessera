// SPDX-License-Identifier: MIT
//
// The knobs and result types of `TestApp`'s driving verbs (`advance`, `settle`, `run_until`),
// split out of `test_app.hpp` so the harness header stays inside the source-size limit. A test
// includes `test_app.hpp` and gets these through it; nothing here depends on the app itself.

#pragma once

#include <cstddef>
#include <cstdint>

namespace tessera::testing {

// How a scripted `advance()` moves time. The frame loop is fixed-step, so a span of simulated time
// is a whole number of ticks; the two knobs below decide how they are spaced.
struct AdvanceConfig {
    // Simulated seconds per tick. 1/60 matches the engine's own event pacing, so a script's timing
    // is the timing a real app sees.
    double tick_seconds = 1.0 / 60.0;
    // Pumps the IO executor (`run_one` + its completion) before each tick. Off for a test that
    // wants to observe "the work is still in flight"; on for one that wants it to finish.
    bool pump_io = true;
};

// What one deterministic step of `settle` / `run_until` covers. The fixed order below is the one
// the guide's hand-written pump loop copied; putting it in one place is what keeps every test from
// re-deriving it (and from getting it wrong, where a wrong order shows up as a one-tick lag or a
// completion that never drains). The field initializers keep it valid with no explicit assignment.
struct SettleConfig {
    // Simulated seconds per step. 1/60 matches the engine's own event pacing.
    double tick_seconds = 1.0 / 60.0;
    // The I/O budget of one step, both queues of `ManualIoExecutor`.
    std::size_t io_budget = 16;
    // The completion-queue drain budget of one step.
    std::size_t completion_budget = 16;
    // The upper bound on steps. `settle` returns `BoundReached` at it rather than looping forever,
    // so a test whose exchange never resolves fails loudly at a named bound instead of hanging.
    std::size_t max_ticks = 64;
    // Pumps the IO executor and delivers the attached fakes before each step. Off freezes the
    // worker half and the fakes - the queued work is the "still in flight" state the test asked to
    // observe - while the completion queue and the loop keep draining, so a settle ends at the
    // first step instead of reporting the frozen work as an unsettled exchange.
    bool pump_io = true;
};

// Which bound a `settle` hit, and the counts that say what the bound cost.
enum class SettleOutcome : std::uint8_t {
    // Nothing was pending (executor, completion queue and timers) on the last step.
    Settled,
    // The configured bound was hit first. Never a silent pass: a caller that requires a settled
    // exchange asserts on the outcome, so a service that never answers is a named failure.
    BoundReached,
};

struct SettleResult {
    SettleOutcome outcome = SettleOutcome::Settled;
    // Steps run, and the totals each step reported, so a test can bound a claim ("it took one
    // step") instead of only a pass/fail.
    std::size_t ticks = 0;
    std::size_t completions = 0;
    std::size_t timers_fired = 0;
    std::size_t io_ran = 0;
};

} // namespace tessera::testing
