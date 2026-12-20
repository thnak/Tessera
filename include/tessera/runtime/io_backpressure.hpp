// SPDX-License-Identifier: MIT
//
// Back-pressure for continuous writers (issue #1859, ADR-147 decision 5).
//
// `IoTaskExecutor::health()` says how loaded a lane is, but a writer of *continuous* work (a
// recording stream, a journal, a state snapshot saved on every change) still has to decide what
// to do with the value it is about to write. This policy answers that question from the lane's
// congestion state:
//
//   * Normal: submit. A one-shot document write used with no in-flight work always lands here,
//     so adopting the policy does not change that case.
//   * Elevated: if the writer already holds work and the new value is idempotent, replace the
//     held value (latest-wins) instead of posting a second write.
//   * Saturated: keep the newest value for a later attempt (`Defer`), or refuse it (`Reject`)
//     when the caller configured that. Either outcome moves a counter: a refused or deferred
//     write is never a silent drop.
//
// The policy is deliberately transport-free: it owns no queue and allocates nothing. The writer
// owns its pending slot and maps `Reject` to its own completion status (the storage modules use
// `StorageErrorCode::Busy`), while `stats()` exposes the cumulative outcomes to diagnostics.
//
// Threading: consult it from the writer's thread. `health()` on the production executor takes the
// lane's tracker lock briefly, so a writer calls this once per value, not once per frame.

#pragma once

#include "tessera/runtime/io_health.hpp"
#include "tessera/runtime/io_task_executor.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace tessera::runtime {

// What a continuous writer should do with the value it is about to write.
enum class IoWriteAction : std::uint8_t {
    Post = 0,     // submit it now; the executor may still refuse at its own bound
    Coalesce = 1, // replace the value already held beside the in-flight write
    Defer = 2,    // keep it (replacing any held value) and retry when the lane recovers
    Reject = 3,   // refuse it; the caller must surface a completion/status, never drop silently
};

[[nodiscard]] constexpr std::string_view io_write_action_name(IoWriteAction action) noexcept {
    switch (action) {
    case IoWriteAction::Post:
        return "post";
    case IoWriteAction::Coalesce:
        return "coalesce";
    case IoWriteAction::Defer:
        return "defer";
    case IoWriteAction::Reject:
        return "reject";
    }
    return "unknown";
}

struct IoBackPressureConfig {
    // Which lane this writer's work goes to. Continuous work defaults to the background lane so a
    // saturated journal cannot reject a save the user is waiting on.
    IoLane lane = IoLane::Background;
    // Saturated: hold the newest value for a retry (true) or refuse it (false). A refusal is
    // counted and the caller must complete with a status; it is never a silent drop.
    bool defer_when_saturated = true;
    // After this many consecutive deferrals the policy refuses instead, so a lane that never
    // recovers cannot grow a writer's held value forever. 0 means no cap. A `Post` or `Coalesce`
    // resets the run: the lane made progress.
    std::size_t max_consecutive_deferrals = 0;
};

class IoBackPressurePolicy {
public:
    struct Stats {
        // Decisions that let the caller submit now.
        std::size_t posted = 0;
        // Values replaced an already-held value instead of posting another write.
        std::size_t coalesced = 0;
        // Values held for a later attempt (counted when the decision is made).
        std::size_t deferred = 0;
        // Values refused; the caller completed them with a status.
        std::size_t rejected = 0;
        // Deferred values that were later posted (the retry succeeded).
        std::size_t released = 0;

        [[nodiscard]] std::size_t total() const noexcept {
            return posted + coalesced + deferred + rejected;
        }
    };

    // `executor` is borrowed and must outlive the policy.
    explicit IoBackPressurePolicy(const IoTaskExecutor& executor,
                                  IoBackPressureConfig config = {}) noexcept
        : executor_(&executor),
          config_(config) {}

    // The decision for a new value. `in_flight` is the writer's own submitted write that has not
    // completed; `pending` is a value it already holds from a previous deferral/coalesce;
    // `idempotent` permits replacing that value with this one.
    //
    // Pure: no counter moves, so a caller can ask before it commits. `consult` is decision +
    // recording, and is what a writer normally calls.
    [[nodiscard]] IoWriteAction decide(bool in_flight, bool pending,
                                       bool idempotent) const noexcept {
        const IoLaneHealth lane = health();
        if (lane.congestion == IoCongestion::Saturated) {
            return config_.defer_when_saturated && !deferrals_exhausted() ? IoWriteAction::Defer
                                                                          : IoWriteAction::Reject;
        }
        if (lane.congestion == IoCongestion::Elevated) {
            if (idempotent && (in_flight || pending)) {
                return IoWriteAction::Coalesce;
            }
            // An ordered value cannot replace an older pending one without losing it, so it waits
            // (or is refused if the caller never wants to hold work).
            if (pending && !idempotent) {
                return config_.defer_when_saturated ? IoWriteAction::Defer : IoWriteAction::Reject;
            }
        }
        return IoWriteAction::Post;
    }

    // Records the decision and returns it, so a call site reads `switch (policy.consult(...))`.
    IoWriteAction consult(bool in_flight, bool pending, bool idempotent) noexcept {
        const IoWriteAction action = decide(in_flight, pending, idempotent);
        switch (action) {
        case IoWriteAction::Post:
            ++stats_.posted;
            if (pending) {
                ++stats_.released;
            }
            consecutive_deferrals_ = 0;
            break;
        case IoWriteAction::Coalesce:
            ++stats_.coalesced;
            consecutive_deferrals_ = 0;
            break;
        case IoWriteAction::Defer:
            ++stats_.deferred;
            ++consecutive_deferrals_;
            break;
        case IoWriteAction::Reject:
            ++stats_.rejected;
            break;
        }
        return action;
    }

    [[nodiscard]] Stats stats() const noexcept {
        return stats_;
    }
    [[nodiscard]] IoCongestion congestion() const noexcept {
        return health().congestion;
    }
    [[nodiscard]] const IoBackPressureConfig& config() const noexcept {
        return config_;
    }
    [[nodiscard]] const IoTaskExecutor& executor() const noexcept {
        return *executor_;
    }
    // Counters are diagnostic state, not load state; a caller that rotates its log window resets
    // them without touching the executor.
    void reset_stats() noexcept {
        stats_ = {};
        consecutive_deferrals_ = 0;
    }

private:
    [[nodiscard]] IoLaneHealth health() const noexcept {
        const IoHealth snapshot = executor_->health();
        return config_.lane == IoLane::Interactive ? snapshot.interactive : snapshot.background;
    }
    [[nodiscard]] bool deferrals_exhausted() const noexcept {
        return config_.max_consecutive_deferrals != 0 &&
               consecutive_deferrals_ >= config_.max_consecutive_deferrals;
    }

    const IoTaskExecutor* executor_;
    IoBackPressureConfig config_;
    Stats stats_;
    std::size_t consecutive_deferrals_ = 0;
};

} // namespace tessera::runtime
