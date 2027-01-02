// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/ui/animation/animation_range.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/animation/scroll_timeline.hpp"
#include "tessera/ui/dirty.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::animation {

using AnimationId = std::uint64_t;
using AnimationCallback = std::function<void(AnimationId)>;
using AnimationListenerId = std::uint64_t;

enum class AnimationKind : std::uint8_t { Animation, Transition };

// The life-cycle events of docs/specs/jsx-intrinsics-v1/common-and-events.md section 5. `Run` is
// only produced by a transition (the web has no animationrun).
enum class AnimationPhase : std::uint8_t { Run, Start, Iteration, End, Cancel };

// The queue is reserved for this many events once. Past it only an `Iteration` event is dropped
// (and counted in `AnimationRuntime::dropped_events`, never lost silently): a `Run`, `Start`, `End`
// or `Cancel` is always queued, because an app that waits for `End` to release a resource or
// advance a state machine would otherwise hang on a busy frame. They are bounded by the number of
// animations alive, so the queue can only grow past the reservation by that many events, once, and
// every dispatch hands the storage back (`grown_events` counts the growths).
inline constexpr std::size_t kMaxPendingAnimationEvents = 256;

// animationend / transitionend analogue. `name_symbol` is the @keyframes name for an animation and
// the transitioned property for a transition; `elapsed` is the active time in seconds (delay
// excluded). `at` is the runtime time the event happened, which orders the events of one tick.
//
// An event is plain data (ADR-120 slice 3): ids and symbols, no string. `name` and `property` are
// views of the process symbol table, valid for the process lifetime, for a listener that wants the
// text; `property_id` is the registered property of a transition (`PropertyId::Count` for a custom
// property or an animation).
struct AnimationEvent {
    AnimationId id = 0;
    std::uint64_t target = 0;
    AnimationKind kind = AnimationKind::Animation;
    AnimationPhase phase = AnimationPhase::End;
    double at = 0.0;
    style::Symbol name_symbol = style::Symbol::None;
    style::Symbol property_symbol = style::Symbol::None;
    style::PropertyId property_id = style::PropertyId::Count;
    std::string_view name;
    std::string_view property;
    double elapsed = 0.0;
};

using AnimationEventListener = std::function<void(const AnimationEvent&)>;

// The scene delivery hook of `AnimationRuntime::dispatch_events`: called for every event after the
// listeners, in queue order. A plain function pointer, so delivery allocates nothing.
using AnimationSceneHook = void (*)(void* context, const AnimationEvent& event);

struct AnimationInput {
    std::uint64_t target = 0;
    style::KeyframeBlock keyframes;
    KeyframeTiming timing;
    AnimationCallback on_complete;
    std::string property;
    bool paused = false;
    AnimationKind kind = AnimationKind::Animation;
    // The underlying values an add/accumulate composition falls back to (animation-composition).
    std::vector<style::Declaration> base = {};
    // The scroll source driving this entry (issue #1721), borrowed like
    // `property_registrations`: the caller keeps the timeline alive while the entry lives. Null
    // (the default) means clock-driven. There is deliberately no `AnimationSpec` carrier in this
    // slice; CSS `animation-timeline` parsing is a later slice.
    const ScrollTimeline* timeline = nullptr;
    // The part of `timeline` the effect spans (`animation-range`); `view_range` says the timeline
    // is a `view()` one, which gives the named phases their meaning.
    AnimationRange range = {};
    bool view_range = false;
    // Reports no life-cycle events: a transition the engine runs on a descendant that inherits the
    // animated value.
    bool silent = false;
};

struct AnimationEntry {
    bool silent = false;
    AnimationId id = 0;
    std::uint64_t target = 0;
    style::KeyframeBlock keyframes;
    KeyframeTiming timing;
    double elapsed = 0.0;
    AnimationCallback on_complete;
    std::string property;
    // The two names as symbols, interned once by `start()`.
    style::Symbol name_symbol = style::Symbol::None;
    style::Symbol property_symbol = style::Symbol::None;
    bool paused = false;
    // Looping and showing nothing where its node is (parked, or visibility:hidden): it keeps its
    // clock but neither wakes the loop nor dirties its node. See `set_unseen`.
    bool unseen = false;
    AnimationKind kind = AnimationKind::Animation;
    std::vector<style::Declaration> base = {};
    // Computed once at start(): every animated property is paint-only and non-essential
    // (property_dirty.hpp). Only such entries freeze under suspend_non_essential().
    bool non_essential = false;
    // Set on an entry in the fill list once the tick that first sampled it has reported it, so a
    // held value is not announced as a change on every later tick (issue #200).
    bool fill_reported = false;
    // The declarations this entry last emitted (already composed), kept so a frozen entry (paused,
    // or suspended by adaptive quality) or a settled fill can re-emit its sample without re-running
    // the interpolation: while frozen or settled the sampled value cannot change, because nothing
    // mutates `elapsed` except the advance half of tick and a restart, and a restart clears the
    // cache. `cache_target_samples` starts the tick's earlier-sample count of the cache's own
    // target when it was stored; composition reads earlier samples of the same target, so a cached
    // sample is only reused when that count still matches (an earlier same-target entry sampled
    // fresh this tick makes the composed value this tick's, not the stored one). The cache is
    // written only by the sampling half of tick, never by a control op, so a base change arriving
    // through a fresh `start` (the only way `base` is set) always starts with an empty cache.
    std::vector<style::Declaration> cached_declarations;
    // The sampled `transform` aggregate (interpolated in typed form) retained beside the cached
    // declarations so a frozen/settled re-emission and paint capture need no text re-parse.
    std::optional<style::TransformValue> cached_transform;
    style::IndividualTransformValues cached_individual;
    std::shared_ptr<const style::SampledPaintValues> cached_paint;
    std::shared_ptr<const style::SampledRawPaintValues> cached_raw_paint;
    bool cache_valid = false;
    // True only when the cache was stored by a settled (fills-loop) emission. A fill that just
    // finished this tick carries an ACTIVE-run cache (its elapsed was clamped to the end after
    // that sample), and `fill_reported` cannot gate reuse: it survives a restart, so a revived
    // fill would inherit a stale mid-run cache. Only a settled-stored cache may be re-emitted
    // for a fill; a restart clears both flags via `clear_cache`.
    bool cache_settled = false;
    std::size_t cache_target_samples = 0;
    // Event progress (docs/specs/jsx-intrinsics-v1/common-and-events.md section 5): when the entry
    // began on the runtime clock, whether `Start` was reported, and the iteration boundaries
    // already reported.
    double start_time = 0.0;
    bool started = false;
    std::uint32_t iterations_reported = 0;
    // The borrowed scroll source of issue #1721 (see `AnimationInput::timeline`), or null for a
    // clock-driven entry. While bound the entry derives its elapsed time from the timeline's
    // progress every tick (never from `dt`), never finishes into `fills_`, emits no progress
    // events, and keeps the loop awake only on ticks where the progress moved
    // (docs/design/animation-runtime/ section 18). `timeline_epoch` is the timeline epoch the
    // entry's current elapsed was derived from, so a tick can tell a moved scrub from a settled
    // one; `timeline_progress` is the progress sampled with it (the wake comparison and tests).
    const ScrollTimeline* timeline = nullptr;
    std::uint64_t timeline_epoch = 0;
    // Whether the last derive changed the sampled progress; the wake test. A narrowed range can
    // hold still while the timeline moves outside it. Only meaningful on the tick that derived.
    bool timeline_moved = false;
    AnimationRange range = {};
    bool view_range = false;
    double timeline_progress = 0.0;
};

struct AnimationSample {
    AnimationId id = 0;
    std::uint64_t target = 0;
    std::vector<style::Declaration> declarations;
    // The interpolated typed `transform` list, when this sample animates `transform` (ADR-085
    // slice 7f). Paint capture resolves the matrix from it without parsing the declaration text.
    std::optional<style::TransformValue> transform;
    // Likewise the `translate`, `rotate` and `scale` longhands this sample moves.
    style::IndividualTransformValues individual;
    // The typed paint-only aggregate values of this sample (ADR-085 slice 7): shadows, clip-path,
    // background layers/geometry, filters and mask-image. Shared with the paint sample (no copy);
    // null when the sample has none. `raw_paint` holds the text fallback for untyped holes.
    std::shared_ptr<const style::SampledPaintValues> paint;
    std::shared_ptr<const style::SampledRawPaintValues> raw_paint;
    // True for a value the runtime already reported and that cannot have changed since: a
    // fill-forwards sample whose elapsed time is pinned, or a scroll-driven sample at a settled
    // offset (issue #1721 slice 2). The sample is still delivered, because style overlays are
    // rebuilt from the samples each sync, but it is not a reason to mark the node dirty: a held
    // animation must not turn every frame into a repaint of its node (issue #200).
    bool held = false;
};

struct AnimationTickResult {
    std::vector<AnimationSample> samples;
    std::vector<AnimationId> finished;
    Dirty dirty = Dirty::Clean;
    bool keep_awake = false;
};

struct AnimationNameState {
    std::size_t active = 0;
    std::size_t settled = 0;
};

class AnimationRuntime {
public:
    AnimationRuntime();

    AnimationId start(AnimationInput input);

    [[nodiscard]] AnimationTickResult tick(double dt);
    // The retained form of `tick`: the same advance, samples and wake state, written into a
    // caller-owned result whose vectors are cleared but keep their capacity, and whose sample
    // slots (and every declaration string inside them) are overwritten in place. A steady-state
    // caller that keeps one result across ticks pays no allocation per tick once the buffers have
    // grown (Campaign Phase 2, P3; the baseline was exactly 2 allocations per running animation
    // per tick plus one for the finished list). The result is only borrowed: it is rewritten by
    // the next `tick_into`, so a caller must not keep it across that call, and must not hand it to
    // a completion callback or an event listener (which run inside the tick, before the result is
    // final). `tick` remains the owning form for cold callers.
    void tick_into(AnimationTickResult& retained, double dt);
    bool pause(AnimationId id);
    bool resume(AnimationId id);
    // Asks `test` about every looping, clock-driven entry and stores the answer as its `unseen`
    // flag. True when an entry that was unseen is shown again, which is a reason for a frame.
    using UnseenTest = bool (*)(void* context, const AnimationEntry& entry);
    bool set_unseen(UnseenTest test, void* context);
    std::size_t pause_target(std::uint64_t target);
    // By-name controls (ADR-120 slice 3). The `Symbol` forms are the implementation: a name is
    // compared as an integer, and a generated or cached symbol costs nothing to pass. The
    // `string_view` forms stay for dynamic text; they `find` the name (a name no animation was
    // started with matches nothing) and delegate.
    std::size_t pause_target_name(std::uint64_t target, style::Symbol name);
    std::size_t pause_target_name(std::uint64_t target, std::string_view name);
    std::size_t resume_target(std::uint64_t target);
    std::size_t resume_target_name(std::uint64_t target, style::Symbol name);
    std::size_t resume_target_name(std::uint64_t target, std::string_view name);
    std::size_t stop_target(std::uint64_t target);
    std::size_t stop_target_name(std::uint64_t target, style::Symbol name);
    std::size_t stop_target_name(std::uint64_t target, std::string_view name);
    bool restart_target_name(std::uint64_t target, style::Symbol name);
    bool restart_target_name(std::uint64_t target, std::string_view name);
    bool restart(AnimationId id);
    bool stop(AnimationId id);
    std::size_t stop_target_property(std::uint64_t target, style::Symbol property);
    std::size_t stop_target_property(std::uint64_t target, std::string_view property);
    void clear();

    // Listeners learn the life of every animation and transition: run, start, iteration, end, and
    // cancel (a stop, a restart or a supersession of an unfinished entry; `clear()` is silent, it
    // is a reset). tick() and the stop/start calls queue events; dispatch_events() delivers them
    // outside the tick mutation, so a listener may freely start, stop or restart animations or
    // add/remove listeners. Returns events delivered. The overload also hands each event to
    // `hook` after the listeners (the frame pipeline's bubbling scene delivery).
    AnimationListenerId add_event_listener(AnimationEventListener listener);
    bool remove_event_listener(AnimationListenerId id);
    std::size_t dispatch_events();
    std::size_t dispatch_events(AnimationSceneHook hook, void* context);
    // Events dropped because the queue was full, since construction.
    [[nodiscard]] std::uint64_t dropped_events() const {
        return dropped_events_;
    }
    // Times a terminal event (run, start, end, cancel) was queued past the reservation, which
    // grew the queue instead of dropping it.
    [[nodiscard]] std::uint64_t grown_events() const {
        return grown_events_;
    }
    [[nodiscard]] std::size_t pending_events() const {
        return pending_events_.size();
    }

    [[nodiscard]] AnimationNameState target_name_state(std::uint64_t target,
                                                       style::Symbol name) const;
    [[nodiscard]] AnimationNameState target_name_state(std::uint64_t target,
                                                       std::string_view name) const;

    [[nodiscard]] std::size_t active() const {
        return entries_.size();
    }
    [[nodiscard]] std::size_t settled() const {
        return fills_.size();
    }
    [[nodiscard]] bool empty() const {
        return entries_.empty();
    }
    // Adaptive quality's last ladder position (#147): non-essential entries stop advancing, keep
    // their elapsed time (so they resume where they stopped) and no longer keep the loop awake. It
    // is independent of `paused`, so a recovery never resumes an animation the app paused itself.
    void set_suspend_non_essential(bool suspend) {
        suspend_non_essential_ = suspend;
    }
    [[nodiscard]] bool suspend_non_essential() const {
        return suspend_non_essential_;
    }
    // Running-or-frozen entries the suspension applies to: non-essential and not paused by the app.
    // Zero means the ladder's pause position has nothing to freeze.
    [[nodiscard]] std::size_t non_essential_active() const;
    // Entries currently frozen by the suspension (diagnostics and tests).
    [[nodiscard]] std::size_t suspended() const;
    void set_reduced_motion(bool enabled) {
        reduced_motion_ = enabled;
    }
    [[nodiscard]] bool reduced_motion() const {
        return reduced_motion_;
    }
    // The sheet's `@property` registrations, borrowed for typed custom-property sampling (the same
    // pointer model as `@keyframes` in the frame pipeline). The caller must keep the vector alive
    // while any entry may sample; null means every custom property keeps the untyped path. A host
    // points this at `CompiledStyleSheet::property_registrations()` and refreshes it when it swaps
    // the sheet.
    void set_property_registrations(const std::vector<style::PropertyRegistration>* registrations) {
        property_registrations_ = registrations;
    }
    [[nodiscard]] const std::vector<style::PropertyRegistration>* property_registrations() const {
        return property_registrations_;
    }
    [[nodiscard]] const std::vector<AnimationEntry>& entries() const {
        return entries_;
    }
    [[nodiscard]] const std::vector<AnimationEntry>& settled_entries() const {
        return fills_;
    }

private:
    // A finished entry awaiting its end-of-tick callback and retention, with the callback taken
    // out at finish time (the entry itself may move into `fills_`).
    struct FinishedCallback {
        AnimationId id = 0;
        AnimationCallback callback;
    };
    std::vector<AnimationEntry> entries_;
    std::vector<AnimationEntry> fills_;
    // Retained tick scratch (see `tick_into`): the finished entries moved out of `entries_` this
    // tick and their callbacks. Both are cleared at the start of every tick, never shrunk, so a
    // steady tick allocates nothing for them.
    std::vector<AnimationEntry> finished_entries_;
    std::vector<FinishedCallback> finished_callbacks_;
    std::vector<std::size_t> finished_slots_; // tick scratch: indices finished this tick
    std::vector<AnimationEvent> pending_events_;
    std::vector<AnimationEvent> dispatching_; // swapped with pending_events_; both stay reserved
    std::vector<std::pair<AnimationListenerId, AnimationEventListener>> listeners_;
    AnimationId next_id_ = 1;
    AnimationListenerId next_listener_id_ = 1;
    double now_ = 0.0;
    bool in_dispatch_ = false;
    std::uint64_t dropped_events_ = 0;
    std::uint64_t grown_events_ = 0;
    bool reduced_motion_ = false;
    bool suspend_non_essential_ = false;
    const std::vector<style::PropertyRegistration>* property_registrations_ = nullptr;
    // Clears an entry's stored sample (see `AnimationEntry::cached_declarations`); called by
    // every restart path, the only control op that moves a settled or frozen entry's clock.
    static void clear_cache(AnimationEntry& entry);
    // True when this tick's derived progress for `entry` moved relative to the epoch recorded
    // before the derive (the wake test of docs/design/animation-runtime/ section 18). A frozen
    // (paused) scroll entry never wakes on scroll alone: play-state wins, so it neither derives
    // nor wakes while paused.
    [[nodiscard]] bool scroll_progress_moved(const AnimationEntry& entry) const;
    void push_event(const AnimationEntry& entry, AnimationPhase phase, double elapsed, double at);
    void report_progress(AnimationEntry& entry);
    void report_cancel(const AnimationEntry& entry);
    void reset_progress(AnimationEntry& entry);
    [[nodiscard]] bool frozen(const AnimationEntry& entry) const {
        return entry.paused || (suspend_non_essential_ && entry.non_essential);
    }
};

} // namespace tessera::ui::animation
