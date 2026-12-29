// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/gesture.hpp"
#include "tessera/ui/gesture_recognizers.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "tessera/ui/scene/scroll_physics.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace tessera::ui {

struct InputPumpConfig {
    // Capacity of the SPSC queue shared with the platform translator.
    std::size_t queue_capacity = 256;
    // Hard bound on events consumed per pump() call; the rest stay queued for the next tick.
    std::size_t max_events_per_tick = 256;
};

// Counters for one pump() call; InputPump::total() accumulates them.
struct InputPumpStats {
    std::uint64_t consumed = 0;
    std::uint64_t dispatched = 0;
    // Consumed but not delivered: no hit target, no focused node, or a lifecycle event
    // (PointerCancel/Focus/Blur) that only updates router state.
    std::uint64_t dropped = 0;
    // True when the queue has overflowed since the last reset; the platform reports the loss.
    bool overflowed = false;
};

// UI-thread input pump: drains the bounded queue under a per-tick budget, coalesces adjacent
// pointer moves, dispatches through the InputRouter, and wakes a render-on-demand RuntimeLoop.
//
// No blocking, no I/O, and no allocation once the queue and sampler are warm (both preallocate in
// the constructor). Handlers run synchronously on the calling (UI) thread. The pump owns the
// queue the platform writes into; hand it to hal::Window::set_input_queue().
//
// Optional gesture pipeline (opt-in, additive): `enable_gestures` registers the built-in
// recognizers on an owned `GestureArena`, and every pumped input event is then fed to the arena
// exactly once, in queue order, after the router dispatched it. Pointer events keep dispatching
// exactly as before; gesture claims never suppress pointer events in v1. Each arena event is
// delivered synchronously to the installed bounded callback, which is invoked only from `pump`
// and `tick` (never during construction or from another thread). The arena's fixed 32-event sink
// bounds one call; extra events beyond that bound are dropped, and no per-event allocation is
// performed. Two-pointer gestures keep per-pointer ids; events for one pointer are delivered in
// queue order and are never reordered relative to that pointer.
//
// Long-press scene dispatch (issue #1328): a LongPress `Began` whose PointerDown target (resolved
// by id in the root last passed to pump()) or an ancestor carries a LongPress binding/listener
// also dispatches one scene `LongPress` event to that node, bubbling through bindings like a
// click. Without a binding the gesture callback alone sees it, which is also the shape a future
// context-menu translation (#1327) composes with: translation may only happen when the long
// press was unhandled. Ended/Canceled never dispatch a scene event.
//
// Gesture props (issue #1861, scroll-and-gestures-v1 section 5.3): every Tap/DoubleTap/Drag/Swipe/
// Pinch/Rotate event whose PointerDown target chain carries a generated binding for that gesture
// dispatches a scene event to the target (capture -> target -> bubble, node-local x/y), before the
// scroll pan default so a handler's `prevent_default` suppresses the pan for that event.
//
// Gesture pan scrolling (part of the same opt-in pipeline): a `Drag` claim whose PointerDown target
// has a scroll container scrolls the innermost scrollable ancestor by the per-move pointer delta in
// logical pixels, with the scroll model's clamp applied on every move. Content follows the pointer,
// so a downward drag decreases `scroll_y`. At a clamped edge the remainder chains to the next
// scroll ancestor while `overscroll-behavior` is `auto`; `contain`/`none` stop it, and only the
// last eligible container stretches. Release starts a fling (using the pump's physics profile)
// and a fast swipe pans and flings the same way. `PointerCancel` ends the pan and releases any
// held stretch on the chain. A press over a non-scrollable chain produces no scroll: the drag
// still reaches the gesture callback and the pointer handlers, because the arena has no scene
// knowledge and pointer events are never suppressed. Wheel routing is untouched.
//
// Built-in pinch zoom (issue #1861): a `Pinch` claim whose PointerDown target resolves to a
// zoomable scroll container (`zoomable`) scales its content, keeping the pinch midpoint under the
// fingers. The scale is `start_zoom * event.scale`, clamped to the container's `minZoom`/`maxZoom`
// on every move; the offset is clamped to the scaled content range so a zoomed container pans and
// scrolls normally. At a limit further pinching changes nothing; `PointerCancel` stops the pinch
// without reverting the scale. A scene `onPinch` handler's `preventDefault` suppresses the default
// zoom for that event, and `touch-action` without `pinch-zoom` gates both delivery and the default.
//
// Built-in double-tap zoom (issue #1861): a touch/pen `DoubleTap` claim whose target resolves to a
// zoomable scroll container toggles between the neutral scale and the double-tap step, keeping the
// tap point under the finger. The transition is a deterministic fixed-time animation stepped from
// the frame loop; under reduced motion it applies immediately. A double tap cancels a fling on the
// target's ancestor chain (and a pending smooth move on the target) so the zoom never fights
// momentum, and it is a no-op when the container is not zoomable or the clamped target is already
// the current scale. A scene `onDoubleTap` handler's `preventDefault` and `touch-action` without
// `pinch-zoom` suppress the default, like pinch.
//
// `touch-action` (stylesheet-v1 section 11): when a drag/swipe starts, the pump intersects the
// computed mask of the hit node and every ancestor (the spec's effective value). A pan in a
// direction no node permits scrolls nothing; the gesture and pointer events are unchanged. The
// same chain gates Pinch/Rotate delivery on `pinch-zoom`, so a refused pinch produces no gesture
// event at all. The direction is the dominant axis of the movement that crossed the drag threshold,
// named by the pointer's direction (`pan-right` is a rightward drag); once a pan starts it may
// continue in any direction. `manipulation` is pan-x pan-y; it does not include `pinch-zoom`.
class InputPump {
public:
    // Gesture delivery callback: a plain function pointer plus opaque user data keeps the
    // per-event path allocation-free (no std::function target to store).
    using GestureCallback = void (*)(void* user, const GestureEvent& event);

    explicit InputPump(InputPumpConfig config = {});

    InputPump(const InputPump&) = delete;
    InputPump& operator=(const InputPump&) = delete;
    InputPump(InputPump&&) = delete;
    InputPump& operator=(InputPump&&) = delete;

    [[nodiscard]] InputQueue& queue() {
        return queue_;
    }
    [[nodiscard]] const InputQueue& queue() const {
        return queue_;
    }
    [[nodiscard]] InputRouter& router() {
        return router_;
    }
    [[nodiscard]] const InputRouter& router() const {
        return router_;
    }

    // Consumes at most max_events_per_tick events, dispatches each through the router (and the
    // gesture arena when enabled), and calls loop.request_frame() when at least one event was
    // consumed (so idle loops wake even when the event is dropped by hit testing).
    InputPumpStats pump(Node& root, runtime::RuntimeLoop& loop);

    [[nodiscard]] InputPumpStats total() const {
        return total_;
    }

    // Turns on the built-in gesture pipeline with `config` (LongPress, Tap/DoubleTap, Swipe, Drag,
    // PinchRotate registrations in that order). Idempotent: a second call only updates the config
    // of the existing arena. Gesture targets are the NodeId of the deepest hit node at
    // PointerDown.
    void enable_gestures(const GestureConfig& config = {});
    [[nodiscard]] bool gestures_enabled() const {
        return gestures_enabled_;
    }
    // Installs the callback that receives every gesture event produced by a pump()/tick() call.
    // `nullptr` clears it. The callback runs synchronously on the pumping thread.
    void set_gesture_callback(GestureCallback callback, void* user = nullptr);

    // The fling/overscroll profile the gesture pan and release use (issue #1861). The default is
    // the neutral Default profile; the window driver sets the selected platform or app override.
    void set_scroll_physics(const ScrollPhysicsProfile& profile) {
        scroll_physics_ = profile;
    }
    [[nodiscard]] const ScrollPhysicsProfile& scroll_physics() const {
        return scroll_physics_;
    }

    // The reduced-motion preference the double-tap zoom default reads (issue #1861): true applies
    // the zoom immediately instead of animating. The window driver refreshes it each pump from the
    // host's media state; a bare pump/test sets it directly.
    void set_reduced_motion(bool reduced) {
        reduced_motion_ = reduced;
    }
    [[nodiscard]] bool reduced_motion() const {
        return reduced_motion_;
    }

    // A hook that sees every event before the router does (overlay dismissal, issue #302). It
    // returns true to consume the event: the router and the gesture arena never see it. `nullptr`
    // clears it. It runs synchronously on the pumping thread and must not block.
    using InputFilter = bool (*)(void* user, Node& root, const InputEvent& event);
    void set_input_filter(InputFilter filter, void* user = nullptr) {
        input_filter_ = filter;
        input_filter_user_ = user;
    }

    // A hook that sees every PointerDown and PointerUp before dispatch, carrying the logical
    // pointer position (the view-transition `"pointer"` origin rule, view-transitions-v1.md section
    // 3.1). `nullptr` clears it. It runs synchronously on the pumping thread and must not block.
    using PointerObserver = void (*)(void* user, const InputEvent& event);
    void set_pointer_observer(PointerObserver observer, void* user = nullptr) {
        pointer_observer_ = observer;
        pointer_observer_user_ = user;
    }
    [[nodiscard]] GestureArena& gesture_arena() {
        return gesture_arena_;
    }
    [[nodiscard]] const GestureArena& gesture_arena() const {
        return gesture_arena_;
    }

    // Advances time-driven recognizers (for example long press) with simulated time in seconds and
    // delivers this tick's gesture events. The application/frame path calls this once per tick
    // with the sampled loop time; the pump never reads the wall clock. No effect when gestures are
    // disabled. Callback delivery is bounded by GestureArena::kMaxEvents per call.
    void tick(double timestamp_s);

    // The owner's rule for a dropped path, applied to the files of a drop before any target sees
    // them; a refused one counts as rejected. The window driver installs the shell module's path
    // check here (platform-shell-v1.md section 8). `nullptr` keeps the queue's own bounds only.
    using FileFilter = bool (*)(std::string_view path);
    void set_file_filter(FileFilter filter) {
        file_filter_ = filter;
    }

    // Accelerator bindings (`InputDispatchResult::accelerator_fired`) that fired during the last
    // pump() call, in dispatch order. Bounded by kMaxFiredPerPump and allocation-free: a burst
    // beyond the bound drops the excess (counted by `dropped_accelerators()`), which a single tick
    // of key events cannot reach in practice. The view is valid until the next pump() call.
    static constexpr std::size_t kMaxFiredPerPump = DragSession::kMaxFired + 16;
    [[nodiscard]] std::span<const BindingId> fired_accelerators() const {
        return std::span<const BindingId>(fired_.data(), fired_count_);
    }
    [[nodiscard]] std::uint64_t dropped_accelerators() const {
        return dropped_accelerators_;
    }

    // The owner's hook, run once at the end of every pump() call that consumed events, after the
    // whole batch was dispatched and before the loop is woken (issue #1183). It receives the
    // router (to refresh behavior outputs from the scene's new interaction state) and the
    // accelerator bindings that fired, so a generated component runs its `useHotkeys` callbacks
    // and recomputes its behavior outputs. It runs synchronously on the pumping thread and must
    // not block. `nullptr` clears it.
    using PostDispatchHook = void (*)(void* user, InputRouter& router,
                                      std::span<const BindingId> fired);
    void set_post_dispatch(PostDispatchHook hook, void* user = nullptr) {
        post_dispatch_ = hook;
        post_dispatch_user_ = user;
    }

    // Issue #1327 hook: runs synchronously after a `ContextMenu` request survives its handlers
    // (a secondary press, Shift+F10 / Menu key, or a touch long-press the arena claimed and this
    // pump translated), before the next input event is dispatched. The app host shows the default
    // text menu for `result.context_menu_target`; `nullptr` clears it. Runs on the pumping thread
    // and must not block. A long-press request synthesizes its scene event here (the arena has no
    // scene knowledge), so the hook also sees long-press requests: `result.context_menu_keyboard`
    // is false and the position is the press point.
    using ContextMenuHook = void (*)(void* user, Node& root, const InputDispatchResult& result);
    void set_context_menu_hook(ContextMenuHook hook, void* user = nullptr) {
        context_menu_hook_ = hook;
        context_menu_user_ = user;
    }

    // Drops queued events, clears the overflow flag, and resets capture/focus plus any in-flight
    // gesture state (no gesture events are emitted by reset).
    void reset();

private:
    // One gesture-pan scroll slot per arena pointer (fixed capacity, no allocation).
    struct PanSlot {
        std::uint32_t pointer_id = 0;
        std::uint64_t target_id = 0;
        float last_dx = 0.0f;
        float last_dy = 0.0f;
        bool active = false;
        // The last few drag positions, oldest first, for the release velocity of a fling
        // (interaction-defaults-v1 section 7.3). A full ring drops its oldest sample.
        std::array<PanSample, 8> samples{};
        std::size_t sample_count = 0;
    };
    static void record_pan_sample(PanSlot& slot, const GestureEvent& event);
    // The release of a drag: a spring-back at a stretched edge, otherwise a fling.
    static void release_pan(Node& container, const PanSlot& slot, double release_t,
                            const ScrollPhysicsProfile& profile);

    // One built-in pinch-zoom slot per arena pointer (fixed capacity, no allocation). `start_zoom`
    // is the container scale when the pinch claimed, so `event.scale` (relative to the two-pointer
    // start distance) resolves to an absolute scale on every move.
    struct PinchSlot {
        std::uint32_t pointer_id = 0;
        std::uint64_t target_id = 0;
        float start_zoom = 1.0f;
        // `GestureEvent::scale` at the claim; later scales are divided by it so the distance that
        // crossed the recognition threshold is consumed by the claim instead of jumping the zoom.
        float base_scale = 1.0f;
        bool active = false;
    };
    // Applies the current arena event batch's Pinch events to a zoomable scroll container. Runs in
    // `pump` only, after the scene gesture dispatch so a handler's prevent_default is known.
    void apply_gesture_pinch(Node& root);
    void clear_pinch_slots();

    // Applies the current arena event batch's DoubleTap events to the innermost zoomable scroll
    // container under the tap (see the class comment). The animation itself lives on the scene
    // node, so this only starts it; `pump` runs it after the pinch default.
    void apply_gesture_double_tap(Node& root);

    void deliver_gestures();
    // Dispatches the scene LongPress event for one arena Began (see the class comment). Resolves
    // the recognizer's stored target id against `gesture_root_`; a removed subtree or an unhosted
    // chain (no LongPress binding/listener) dispatches nothing.
    void dispatch_long_press(const GestureEvent& event);
    // Issue #1861: routes the six gesture EventTypes to the scene when the hit chain carries a
    // binding and records each event's `prevent_default` for the scroll-pan default.
    void dispatch_gesture_scene(Node& root);
    [[nodiscard]] static bool chain_has_event_binding(const Node& target, EventType type);
    [[nodiscard]] static bool chain_has_long_press_binding(
        const Node& target); // Issue #1327: translate a claimed touch long-press into a ContextMenu
                             // request at its press
    // point. Runs where the arena batch is consumed, before the gesture callback, so a handler's
    // `preventDefault` is known before observers see the gesture.
    void apply_context_menu_long_press(Node& root);
    // In-app drag (ADR-091): a won long press lifts an armed touch press, and what the session
    // fired joins `fired_accelerators()`.
    void apply_drag_long_press(Node& root);
    void filter_files(FileList& files) const;
    void collect_drag_fired();
    void record_fired(BindingId id);
    // Applies the current arena event batch to the scroll model (see the class comment). Runs in
    // `pump` only: a NodeId is resolved against the root passed there, and time-driven ticks never
    // emit drag events.
    void apply_gesture_pan(Node& root);
    void clear_pan_slots();

    InputPumpConfig config_;
    InputQueue queue_;
    InputSampler sampler_;
    InputRouter router_;
    InputPumpStats total_;

    bool gestures_enabled_ = false;
    InputFilter input_filter_ = nullptr;
    void* input_filter_user_ = nullptr;
    FileFilter file_filter_ = nullptr;
    PointerObserver pointer_observer_ = nullptr;
    void* pointer_observer_user_ = nullptr;
    PostDispatchHook post_dispatch_ = nullptr;
    void* post_dispatch_user_ = nullptr;
    std::array<BindingId, kMaxFiredPerPump> fired_{};
    std::size_t fired_count_ = 0;
    std::uint64_t dropped_accelerators_ = 0;
    GestureCallback gesture_callback_ = nullptr;
    void* gesture_user_ = nullptr;
    // The root last passed to pump(): tick()-driven gestures resolve their PointerDown target id
    // against it (the arena stores only the id, never a pointer).
    Node* gesture_root_ = nullptr;
    ContextMenuHook context_menu_hook_ = nullptr;
    void* context_menu_user_ = nullptr;
    GestureArena gesture_arena_;
    // One flag per arena event of the current pump call (issue #1861): true when the scene
    // gesture dispatch set prevent_default, suppressing the scroll-pan default for it.
    std::array<bool, GestureArena::kMaxEvents> gesture_blocked_{};
    ScrollPhysicsProfile scroll_physics_ = kDefaultScrollPhysics;
    // Reduced motion applies the double-tap zoom immediately (issue #1861).
    bool reduced_motion_ = false;
    LongPressRecognizer long_press_recognizer_;
    TapRecognizer tap_recognizer_;
    SwipeRecognizer swipe_recognizer_;
    DragRecognizer drag_recognizer_;
    PinchRotateRecognizer pinch_rotate_recognizer_;
    std::array<PanSlot, GestureArena::kMaxPointers> pan_slots_{};
    std::array<PinchSlot, GestureArena::kMaxPointers> pinch_slots_{};
};

} // namespace tessera::ui
