// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/presence.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

namespace tessera::ui {

class Node;
class UpdateScheduler;
namespace responsive {
class EnvironmentSet;
}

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
    // Presence state-machine step (ADR-139): `dt` advances exit timeouts; `style_synced` is true
    // for the post-style pass that clears the "awaiting first style" mark and can retire a state
    // whose animations did not start. Returns true when the component scheduled an update.
    using PresenceFn = bool (*)(void* context, double dt, bool style_synced);

    UpdateFn update = nullptr;
    void* context = nullptr;
    // Declared after `context` so `UpdateTicket{update, context}` keeps meaning what it did.
    TickFn tick = nullptr;
    MotionFn motion = nullptr;
    SyncFn sync = nullptr;
    IdleFn idle = nullptr;
    PresenceFn presence = nullptr;

    // Marks the owner dirty. While detached the mark is held and `attach` queues the ticket, so a
    // value handed to a component before it joins the scheduler is applied at the first flush
    // instead of dropped: a subtree mounted late receives its props while its grandchildren are
    // still detached. Headless tests that call `update()` by hand ignore the mark. UI-thread only
    // (asserted in debug builds).
    void schedule();

    // Runs `fn(context)` once, after the next flush has no dirty ticket left: for work that must
    // see where every update ended up, not one step of the way (a controlled text field comparing
    // its buffer with the value). Asking again before it ran adds nothing. A no-op while detached.
    void after_flush(UpdateFn fn);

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

// The window's route history as its host drives it (navigation-v1.md section 10.1). The
// `NavController` built over a scheduler registers itself here, so no app wires its frame boundary.
struct RouteDriver {
    void* user = nullptr;
    // Publishes the pending route; called by the host at the start of each frame, before the flush.
    void (*frame_boundary)(void* user) = nullptr;
    // One step through the history; true when consumed (moved, or held by a blocker).
    bool (*back)(void* user) = nullptr;
    bool (*forward)(void* user) = nullptr;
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
    // Asks an idle loop for a frame, for work published at the frame boundary rather than by a
    // ticket. A no-op without a wake hook.
    void request_frame() const {
        if (wake_ != nullptr) {
            wake_(wake_context_);
        }
    }

    // One driver per window; the latest wins. `clear` removes it only while `user` still holds it.
    void set_route_driver(const RouteDriver& driver) {
        route_driver_ = driver;
    }
    void clear_route_driver(const void* user) {
        if (route_driver_.user == user) {
            route_driver_ = {};
        }
    }
    [[nodiscard]] const RouteDriver& route_driver() const {
        return route_driver_;
    }
    // The environment consumers (`useBreakpoint`, `useMediaQuery`, ...) of the components on this
    // scheduler; a generated component joins it in `attach_scheduler` and the window's host pushes
    // to it, in whichever order the two happen. Created on first use.
    [[nodiscard]] const std::shared_ptr<responsive::EnvironmentSet>& environment();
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

    // Steps every attached presence state machine (ADR-139). The frame pipeline calls it after the
    // animation tick (animations have finished for this tick) and the host calls the style-synced
    // form after a style pass (animations for the new states have just started). Returns true when
    // a state changed and queued its owner; the caller flushes the scheduler.
    bool tick_presence(double dt, bool style_synced);

    // Runtime-config caps and host facts the generated presence state machine reads.
    void set_presence_limits(PresenceLimits limits) {
        presence_limits_ = limits;
    }
    [[nodiscard]] PresenceLimits presence_limits() const {
        return presence_limits_;
    }
    void set_skip_animations(bool skip) {
        skip_animations_ = skip;
    }
    [[nodiscard]] bool skip_animations() const {
        return skip_animations_;
    }
    // Whether the subtree rooted at `root` has any running animation in the host's animation
    // runtime. Installed by AppHost; false (no animations) for a scheduler without a host.
    using PresenceAnimatingFn = bool (*)(void* context, const Node& root);
    void set_presence_animating(PresenceAnimatingFn fn, void* context) {
        presence_animating_ = fn;
        presence_animating_context_ = context;
    }
    [[nodiscard]] bool presence_animating(const Node& root) const {
        return presence_animating_ != nullptr &&
               presence_animating_(presence_animating_context_, root);
    }
    // Diagnostic sink (`TESSERA_PRESENCE_TIMEOUT`, generated at runtime), installed by AppHost.
    using DiagnosticFn = void (*)(void* context, const char* code);
    void set_diagnostic_sink(void* context, DiagnosticFn fn) {
        diagnostic_context_ = context;
        diagnostic_fn_ = fn;
    }
    void report_diagnostic(const char* code) const {
        if (diagnostic_fn_ != nullptr) {
            diagnostic_fn_(diagnostic_context_, code);
        }
    }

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
    void defer(UpdateTicket& ticket, UpdateTicket::UpdateFn fn);
    void run_deferred();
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
    std::vector<UpdateTicket*> presence_list_;
    // `after_flush` requests; a detached ticket's entry is nulled. Capacity is kept.
    struct Deferred {
        UpdateTicket* ticket = nullptr;
        UpdateTicket::UpdateFn fn = nullptr;
    };
    std::vector<Deferred> deferred_;
    std::size_t holes_ = 0;
    bool lists_stale_ = false;
    std::uint32_t max_passes_ = kDefaultMaxPasses;
    bool pending_ = false;
    bool flushing_ = false;
    std::uint64_t next_order_ = 1;
    std::uint64_t running_order_ = 0; // the ticket whose update() is running; 0 outside a flush
    bool reduced_motion_ = false;
    WakeFn wake_ = nullptr;
    RouteDriver route_driver_;
    std::shared_ptr<responsive::EnvironmentSet> environment_;
    void* wake_context_ = nullptr;
    UpdateFlushStats total_;
    std::uint64_t pass_limit_hits_ = 0;
    PresenceLimits presence_limits_{};
    bool skip_animations_ = false;
    PresenceAnimatingFn presence_animating_ = nullptr;
    void* presence_animating_context_ = nullptr;
    DiagnosticFn diagnostic_fn_ = nullptr;
    void* diagnostic_context_ = nullptr;
    std::thread::id owner_ = std::this_thread::get_id();
};

} // namespace tessera::ui
