// SPDX-License-Identifier: MIT

// The life-cycle events of the animation runtime (docs/specs/jsx-intrinsics-v1/
// common-and-events.md section 5): the bounded queue, per-entry progress (start, iteration), the
// cancel report, and delivery to listeners and the scene hook. Split out of runtime.cpp, which sits
// at its line limit.

#include "tessera/ui/animation/runtime.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui::animation {
namespace {

// The active duration (`duration * iterations`), 0 for a zero-duration entry and infinite for an
// infinite one. Never NaN, which `0 * inf` would be.
double active_total(const AnimationEntry& entry) {
    if (entry.timing.duration <= 0.0) {
        return 0.0;
    }
    return entry.timing.duration * entry.timing.iterations;
}

} // namespace

AnimationRuntime::AnimationRuntime() {
    pending_events_.reserve(kMaxPendingAnimationEvents);
    dispatching_.reserve(kMaxPendingAnimationEvents);
}

void AnimationRuntime::push_event(const AnimationEntry& entry, AnimationPhase phase, double elapsed,
                                  double at) {
    if (entry.silent) {
        return;
    }
    if (pending_events_.size() >= kMaxPendingAnimationEvents) {
        if (phase == AnimationPhase::Iteration) {
            ++dropped_events_;
            return;
        }
        // A run, start, end or cancel is never dropped (ADR-120 slice 3); the queue grows instead.
        ++grown_events_;
    }
    AnimationEvent event;
    event.id = entry.id;
    event.target = entry.target;
    event.kind = entry.kind;
    event.phase = phase;
    event.at = at;
    event.name_symbol =
        entry.kind == AnimationKind::Transition ? entry.property_symbol : entry.name_symbol;
    event.property_symbol = entry.property_symbol;
    event.property_id = style::property_id(entry.property);
    event.name = style::symbols().name(event.name_symbol);
    event.property = style::symbols().name(event.property_symbol);
    event.elapsed = elapsed;
    pending_events_.push_back(std::move(event));
}

void AnimationRuntime::report_progress(AnimationEntry& entry) {
    const double delay = entry.timing.delay;
    const double duration = entry.timing.duration;
    const double total = active_total(entry);
    if (!entry.started) {
        if (entry.elapsed < delay) {
            return;
        }
        entry.started = true;
        // A negative delay starts the entry part-way in: the web reports that offset, and the
        // iterations it already passed are not announced.
        const double offset = delay < 0.0 ? std::min(-delay, total) : 0.0;
        if (duration > 0.0) {
            entry.iterations_reported = static_cast<std::uint32_t>(std::floor(offset / duration));
        }
        push_event(entry, AnimationPhase::Start, offset, entry.start_time + std::max(delay, 0.0));
    }
    if (duration <= 0.0) {
        return;
    }
    const double active = std::min(entry.elapsed - delay, total);
    const double boundaries = std::floor(active / duration);
    // An unseen entry may not have ticked for minutes: a browser reports one iteration per frame,
    // so only the latest boundary of the gap is announced.
    if (entry.unseen && boundaries - 1.0 > static_cast<double>(entry.iterations_reported)) {
        entry.iterations_reported = static_cast<std::uint32_t>(boundaries) - 1;
    }
    // Bounded so one huge step of an infinite animation cannot spin; the queue bound applies too.
    for (std::size_t budget = kMaxPendingAnimationEvents;
         budget > 0 && static_cast<double>(entry.iterations_reported) + 1.0 <= boundaries;
         --budget) {
        const double at_active = (static_cast<double>(entry.iterations_reported) + 1.0) * duration;
        if (!(at_active < total)) {
            break; // the last boundary is the end, which reports itself
        }
        ++entry.iterations_reported;
        push_event(entry, AnimationPhase::Iteration, at_active,
                   entry.start_time + delay + at_active);
    }
}

void AnimationRuntime::report_cancel(const AnimationEntry& entry) {
    const double active =
        std::clamp(entry.elapsed - entry.timing.delay, 0.0, std::max(active_total(entry), 0.0));
    push_event(entry, AnimationPhase::Cancel, active, now_);
}

void AnimationRuntime::reset_progress(AnimationEntry& entry) {
    entry.started = false;
    entry.iterations_reported = 0;
    entry.start_time = now_;
}

AnimationListenerId AnimationRuntime::add_event_listener(AnimationEventListener listener) {
    if (!listener) {
        return 0;
    }
    const AnimationListenerId id = next_listener_id_++;
    listeners_.emplace_back(id, std::move(listener));
    return id;
}

bool AnimationRuntime::remove_event_listener(AnimationListenerId id) {
    const auto found = std::find_if(listeners_.begin(), listeners_.end(),
                                    [&](const auto& entry) { return entry.first == id; });
    if (found == listeners_.end()) {
        return false;
    }
    listeners_.erase(found);
    return true;
}

std::size_t AnimationRuntime::dispatch_events() {
    return dispatch_events(nullptr, nullptr);
}

std::size_t AnimationRuntime::dispatch_events(AnimationSceneHook hook, void* context) {
    if (pending_events_.empty() || in_dispatch_) {
        return 0;
    }
    in_dispatch_ = true;
    // Swap, not move: both buffers keep their reserved capacity, so a steady frame allocates
    // nothing, and events a listener queues land in the (now empty) pending buffer for next time.
    dispatching_.clear();
    dispatching_.swap(pending_events_);
    const auto snapshot = listeners_;
    for (const AnimationEvent& event : dispatching_) {
        for (const auto& [id, listener] : snapshot) {
            // A listener removed by an earlier listener in this dispatch must not run.
            const bool alive = std::any_of(listeners_.begin(), listeners_.end(),
                                           [&](const auto& entry) { return entry.first == id; });
            if (alive) {
                listener(event);
            }
        }
        if (hook != nullptr) {
            hook(context, event);
        }
    }
    in_dispatch_ = false;
    return dispatching_.size();
}

} // namespace tessera::ui::animation
