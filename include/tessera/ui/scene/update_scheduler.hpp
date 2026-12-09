// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <thread>
#include <vector>

namespace tessera::ui {

class UpdateScheduler;

// One per generated component. A setter marks its ticket; the scheduler runs the component's
// `update()` once at the next flush. The ticket must keep a stable address between `attach` and
// `detach` (generated components are built in place and never moved while mounted).
struct UpdateTicket {
    using UpdateFn = void (*)(void* context);
    // Per-frame animation step (`useAnimatedValue`): advances the owner's animated values by `dt`
    // seconds and returns true while any is still moving. Optional; a component without animated
    // values leaves it null and costs nothing per frame.
    using TickFn = bool (*)(void* context, double dt);
    // Applies the host's reduced-motion preference to the owner's animated values (they snap).
    using MotionFn = void (*)(void* context, bool reduced);
    // Post-layout sync (issue #1218): realizes the owner's virtual-list windows from the scroll
    // offset and viewport the last layout produced. Returns true when a window changed, so the
    // host lays the new rows out in the same frame. Optional; null costs nothing.
    using SyncFn = bool (*)(void* context);
    // Deferred work for a quiet scene (ADR-087 slice 6, `mount="idle"`): does ONE unit of it and
    // returns true when it did, so the host calls again. Optional; null costs nothing.
    using IdleFn = bool (*)(void* context);

    UpdateFn update = nullptr;
    void* context = nullptr;
    // Declared after `context` so `UpdateTicket{update, context}` keeps meaning what it did.
    TickFn tick = nullptr;
    MotionFn motion = nullptr;
    SyncFn sync = nullptr;
    IdleFn idle = nullptr;

    // Marks the owner dirty. A no-op while detached, so headless tests that call `update()`
    // by hand keep working. UI-thread only (asserted in debug builds).
    void schedule();

    [[nodiscard]] bool attached() const {
        return scheduler_ != nullptr;
    }
    [[nodiscard]] bool queued() const {
        return queued_;
    }

private:
    friend class UpdateScheduler;
    UpdateScheduler* scheduler_ = nullptr;
    bool queued_ = false;
    // Attach sequence number: attach order is flush order, so a mark made during a flush knows
    // whether the ticket is still ahead of the running one in the same pass (ADR-056 decision 4).
    std::uint64_t order_ = 0;
    std::uint32_t slot_ = 0; // the position in the scheduler's ticket vector (O(1) detach)
};

// Counters of one `flush()`; `UpdateScheduler::total()` accumulates them.
struct UpdateFlushStats {
    std::uint32_t updated = 0;
    std::uint32_t passes = 0;
    // True when the pass budget ran out: remaining dirty tickets stay queued for the next flush
    // and the loop is woken again (a setter cycle is reported instead of spinning).
    bool pass_limit_hit = false;
};

// Per-window dirty-component queue (issue #5). Setters raise tickets; the host calls `flush()`
// once per tick after completions and input were drained and before style/layout, so one frame
// sees every state change made before it. Components flush in attach order, which is mount order:
// a parent mounts before its children, so a parent's `update()` runs first.
//
// Everything runs on the UI thread. Other threads must hand work over through the async
// completion queue and call setters from the completion callback; `schedule()` asserts the
// owner thread in debug builds and does no locking. No allocation after `reserve`.
class UpdateScheduler {
public:
    // Re-entrant dirtying (a setter called from `update()`) re-runs the pass; this bounds it.
    static constexpr std::uint32_t kDefaultMaxPasses = 8;

    // Wake hook, called on the dirty edge (clean -> dirty) so an idle render-on-demand loop
    // runs a frame. Typically forwards to `RuntimeLoop::request_frame()`.
    using WakeFn = void (*)(void* context);

    explicit UpdateScheduler(std::uint32_t max_passes = kDefaultMaxPasses);

    UpdateScheduler(const UpdateScheduler&) = delete;
    UpdateScheduler& operator=(const UpdateScheduler&) = delete;

    void set_wake(WakeFn wake, void* context);
    void reserve(std::size_t components);

    // Registers `ticket` (idempotent). `detach` removes it and clears its queued mark; both are
    // UI-thread operations. Detach every ticket before the scheduler or the component dies.
    void attach(UpdateTicket& ticket);
    void detach(UpdateTicket& ticket);

    // Reduced-motion preference of the window. A change reaches every attached ticket's `motion`
    // hook, and a ticket attached later receives the current value, so a component mounted while
    // the preference is on never animates.
    void set_reduced_motion(bool reduced);
    [[nodiscard]] bool reduced_motion() const {
        return reduced_motion_;
    }

    // Steps every attached ticket's animations by `dt` seconds, in attach order. The host calls
    // this once per tick before `flush()`, so an animated value that moved (its tick schedules the
    // owner) is applied in the same frame. Returns true, and wakes the loop, while any ticket is
    // still animating so the next frame is requested. Non-finite or negative `dt` is ignored.
    bool tick(double dt);

    // Runs every attached ticket's `sync` hook in attach order. The host calls it after layout was
    // applied (and again after a relayout it asked for); true means some window changed and the
    // tree needs another restyle/layout pass.
    bool sync_layout();

    // Runs one unit of deferred work from the first attached ticket that has some (its `idle`
    // hook), in attach order. The host calls it only from a settled scene, one unit per turn, so a
    // large build never blocks more than its own unit. True when a unit ran: another may be
    // waiting, so the host polls its input and calls again.
    bool run_idle();

    // Runs each queued ticket's `update()` in attach order, repeating while updates re-dirty
    // tickets, up to the pass budget.
    UpdateFlushStats flush();

    [[nodiscard]] bool pending() const {
        return pending_;
    }
    [[nodiscard]] std::size_t attached_count() const {
        return tickets_.size() - holes_;
    }
    [[nodiscard]] const UpdateFlushStats& total() const {
        return total_;
    }
    [[nodiscard]] std::uint64_t pass_limit_hits() const {
        return pass_limit_hits_;
    }

private:
    friend struct UpdateTicket;
    void mark(UpdateTicket& ticket);
    [[nodiscard]] bool on_owner_thread() const;

    // Rebuilds the per-hook lists (and drops detached holes) after an attach or detach, so a frame
    // visits the tickets that have a `tick`, `sync` or `idle` hook and not every component of the
    // scene: a 3,000-row table mounts 3,000 tickets, almost none of which animate.
    void refresh_lists();
    void compact();

    std::vector<UpdateTicket*> tickets_; // attach order; a detached ticket leaves a null hole
    std::vector<UpdateTicket*> tick_list_;
    std::vector<UpdateTicket*> sync_list_;
    std::vector<UpdateTicket*> idle_list_;
    std::size_t holes_ = 0;
    bool lists_stale_ = false;
    std::uint32_t max_passes_ = kDefaultMaxPasses;
    bool pending_ = false;
    bool flushing_ = false;
    std::uint64_t next_order_ = 1;
    std::uint64_t running_order_ = 0; // the ticket whose update() is running; 0 outside a flush
    bool reduced_motion_ = false;
    WakeFn wake_ = nullptr;
    void* wake_context_ = nullptr;
    UpdateFlushStats total_;
    std::uint64_t pass_limit_hits_ = 0;
    std::thread::id owner_ = std::this_thread::get_id();
};

} // namespace tessera::ui
