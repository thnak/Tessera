// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/shared_element.hpp"
#include "tessera/ui/animation/view_transition_pseudo.hpp"
#include "tessera/ui/animation/view_transition_spec.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace tessera::ui::animation {

namespace detail {
struct ViewTransitionCompletionState;
} // namespace detail

// Promise equivalent for `ready` / `finished`. It resolves at a tick boundary (inside
// `ViewTransitionController::tick`), never from `skip()` itself.
class ViewTransitionCompletion {
public:
    ViewTransitionCompletion() = default;

    [[nodiscard]] bool resolved() const;
    // None when the transition ran normally; otherwise why it ended early.
    [[nodiscard]] ViewTransitionSkipReason reason() const;
    // Runs `callback` at the resolving tick boundary, or at once if already resolved.
    void then(std::function<void()> callback) const;

private:
    friend class ViewTransitionController;
    explicit ViewTransitionCompletion(std::shared_ptr<detail::ViewTransitionCompletionState> s)
        : state_(std::move(s)) {}
    std::shared_ptr<detail::ViewTransitionCompletionState> state_;
};

class ViewTransitionController;

struct ViewTransitionHandle {
    // Old image captured, update applied, first composed frame ready.
    ViewTransitionCompletion ready;
    // Last frame presented and textures released (or the transition was skipped).
    ViewTransitionCompletion finished;

    // Safe to call more than once and after the transition ended.
    void skip() const;

private:
    friend class ViewTransitionController;
    ViewTransitionController* owner_ = nullptr;
    std::uint64_t id_ = 0;
};

// The two window-sized textures A (old) and B (new). A null provider models an unbounded pool;
// a real one comes from the texture pool (resource-lifecycle-v1.md).
class ViewTransitionTextures {
public:
    virtual ~ViewTransitionTextures() = default;
    // Pixel size of each texture. False when allocation fails (the transition is skipped).
    virtual bool acquire(std::uint32_t width_px, std::uint32_t height_px) = 0;
    virtual void release() = 0;
};

enum class ViewTransitionState : std::uint8_t {
    Idle,
    Capturing,
    Updating,
    Composing,
};

enum class ViewTransitionOutcome : std::uint8_t {
    None,
    Finished,
    Skipped,
};

// Optional observer for skip diagnostics (spec section 11). The runtime wires it to the structured
// logger; a skip reports its reason and the two-texture byte request against `viewTransitionMaxMb`,
// so a budget refusal (and every other skip) is observable without polling. Called once at the tick
// boundary that ends the transition; a function pointer plus context keeps the frame path free of
// allocation.
struct ViewTransitionDiagnostics {
    void* context = nullptr;
    void (*on_skip)(void* context, ViewTransitionSkipReason reason, std::uint64_t requested_bytes,
                    std::uint64_t limit_bytes) = nullptr;
};

// Named-subtree capture hooks (element-transitions-v1 section 4.3, issue #1811). The host
// installs a pair of snapshots-of-the-scene callbacks: `capture_old` runs during Capturing before
// the update function, `capture_new` during Updating after it. Pairing, duplicate/budget
// diagnostics and group sampling then happen inside the controller; a null callback leaves the
// transition root-only.
struct ViewTransitionSharedCapture {
    void* context = nullptr;
    void (*capture)(void* context, SharedElementSnapshot& out) = nullptr;
    SharedElementDiagnosticSink diagnostics;
};

// Host render hooks for the split lifecycle (ADR-139, issue #1811). A GPU host renders the old
// root/group snapshots during `capture_old` (after the old shared metadata and root targets are
// acquired, before the update runs) and the new snapshots during `capture_new` (after the new UI
// has been styled/laid out and the new shared metadata paired).
struct ViewTransitionHooks {
    void* context = nullptr;
    void (*capture_old)(void* context) = nullptr;
    void (*capture_new)(void* context) = nullptr;
};

// The view-transition state machine (spec section 4). It owns lifecycle, policy (reduced motion,
// power, budget, interruption) and progress on the simulation clock; the compositor reads
// `pseudo_tree()` each frame. Single-threaded: call from the UI thread at tick boundaries.
class ViewTransitionController {
public:
    explicit ViewTransitionController(ViewTransitionTextures* textures = nullptr);
    ~ViewTransitionController();
    ViewTransitionController(const ViewTransitionController&) = delete;
    ViewTransitionController& operator=(const ViewTransitionController&) = delete;

    void set_environment(const ViewTransitionEnvironment& env);
    void set_textures(ViewTransitionTextures* textures) {
        if (textures == textures_) {
            return;
        }
        if (textures_held_ && textures_ != nullptr) {
            textures_->release();
        }
        textures_ = textures;
        textures_held_ = false;
    }
    // While true a queued transition waits instead of starting: the host's earlier capture
    // commands are still on the GPU, and a new capture would record over the vertex and clip data
    // they read. The queue keeps ticking, so the transition starts the frame the captures finish.
    void set_capture_busy(bool busy) noexcept {
        capture_busy_ = busy;
    }
    void set_diagnostics(ViewTransitionDiagnostics diagnostics) {
        diagnostics_ = diagnostics;
    }
    void set_shared_element_capture(ViewTransitionSharedCapture capture) {
        shared_capture_ = capture;
    }
    void set_hooks(ViewTransitionHooks hooks) {
        hooks_ = hooks;
    }

    // Said by `capture_new` when the new UI painted stand-ins for pictures still decoding: the
    // transition holds on the old image and captures again each tick, for a bounded time, so the
    // snapshot that animates in is the sharp one.
    void set_new_capture_incomplete(bool incomplete) noexcept {
        new_capture_incomplete_ = incomplete;
    }

    // A renderer is attached that paints the old image: whatever restyles the page must wait for
    // it, or the old image shows the new styles.
    [[nodiscard]] bool captures_images() const noexcept {
        return hooks_.capture_old != nullptr;
    }

    // Queues the update; it runs at the next `tick`. Several starts in one tick run every update
    // in call order and produce one transition that uses the last call's spec.
    ViewTransitionHandle start(std::function<void()> update, const ViewTransitionSpec& spec);

    // Tick boundary at simulation time `now_seconds`. Rethrows the first exception an update
    // threw (after the transition is skipped) so the nearest error boundary sees it.
    void tick(double now_seconds);
    // Two-phase host entry used by the frame pipeline so the update runs before the new UI's
    // style/layout pass and the new snapshot is taken after it. `begin_update` performs Capturing
    // and runs the update callback; `commit_update` captures the new shared metadata, pairs,
    // renders new snapshots through the hooks and enters Composing. `tick` runs both back to back
    // for the standalone controller. Returns false from begin_update when nothing was pending.
    bool begin_update(double now_seconds);
    void commit_update(double now_seconds);

    // Skips the running transition, or the queued one. Resolution happens at the next tick.
    void skip();
    // The host could not capture or compose the images: ends the running transition with
    // `reason` (the new UI is already committed, so the next frame draws it directly with full
    // damage). A no-op unless Composing. Resolution happens at the next tick, like skip().
    void abort(ViewTransitionSkipReason reason);
    // Drops everything without running any callback (runtime shutdown).
    void shutdown();

    [[nodiscard]] ViewTransitionState state() const {
        return state_;
    }
    [[nodiscard]] ViewTransitionOutcome last_outcome() const {
        return outcome_;
    }
    [[nodiscard]] ViewTransitionSkipReason last_skip_reason() const {
        return last_skip_reason_;
    }
    // Transitions ended (finished or skipped) since construction; a host compares it between
    // ticks to report each end once.
    [[nodiscard]] std::uint64_t outcome_count() const {
        return outcome_count_;
    }
    [[nodiscard]] const ViewTransitionEnvironment& environment() const {
        return env_;
    }
    // True while a transition is queued or composing: the loop must keep ticking.
    [[nodiscard]] bool needs_tick() const {
        return state_ != ViewTransitionState::Idle || !pending_.empty();
    }
    // True while a started transition is queued to run its update at the next tick.
    [[nodiscard]] bool has_pending() const {
        return !pending_.empty();
    }
    // True when a skip/abort/finish queued completions that the next tick will deliver.
    [[nodiscard]] bool has_pending_resolutions() const {
        return !resolutions_.empty();
    }
    // True during the update function: CSS transitions and animations must not start for the
    // style recalculation this call causes (spec section 4, step 2).
    [[nodiscard]] bool suppress_style_transitions() const {
        return suppress_style_;
    }
    // The last tick composed a frame (or a skip ended a composition): damage is the full window.
    [[nodiscard]] bool full_damage() const {
        return full_damage_;
    }
    // True when the running transition started by interrupting another: the old image is the
    // currently composed output, not the last presented frame.
    [[nodiscard]] bool old_image_is_composed_output() const {
        return old_is_composed_;
    }
    [[nodiscard]] const ViewTransitionPseudoTree& pseudo_tree() const {
        return tree_;
    }
    [[nodiscard]] std::uint64_t transition_counter() const {
        return counter_;
    }
    [[nodiscard]] ViewTransitionEffect active_effect() const {
        return resolved_.effect;
    }
    [[nodiscard]] std::uint32_t composed_frames() const {
        return composed_frames_;
    }
    // Deterministic seed for V1.1 shader effects: hash(transition counter, effect id).
    [[nodiscard]] std::uint32_t seed() const;

    // The paired/unpaired groups captured for the running transition (empty when root-only or
    // idle), and the sample at the last composed progress.
    [[nodiscard]] const SharedElementPlan& shared_plan() const {
        return shared_plan_;
    }
    [[nodiscard]] const SharedElementSnapshot& shared_old_snapshot() const {
        return shared_old_snapshot_;
    }
    [[nodiscard]] const SharedElementSample& shared_elements() const {
        return shared_sample_;
    }
    // True once after a tick ran an update function: the host's style recalculation caused by
    // that update must not start `:entering`/`:exiting` animations (element-transitions-v1
    // section 7). Consumed by the style bridge.
    [[nodiscard]] bool consume_suppress_presence() {
        const bool value = suppress_presence_;
        suppress_presence_ = false;
        return value;
    }

private:
    struct Pending;
    friend struct ViewTransitionHandle;

    void skip_id(std::uint64_t id);
    void begin(double now);
    void compose(double now);
    void hold_for_new_capture(double now);
    void end_active(ViewTransitionSkipReason reason, bool normal);
    void queue_resolve(const std::shared_ptr<detail::ViewTransitionCompletionState>& state,
                       ViewTransitionSkipReason reason);
    void drain();
    ViewTransitionSkipReason policy_skip(const ViewTransitionSpec& spec) const;

    ViewTransitionTextures* textures_ = nullptr;
    ViewTransitionEnvironment env_;
    ViewTransitionDiagnostics diagnostics_;
    ViewTransitionSharedCapture shared_capture_;
    ViewTransitionHooks hooks_;
    SharedElementSnapshot shared_old_snapshot_;
    SharedElementPlan shared_plan_;
    ViewTransitionSpec active_spec_;
    SharedElementSample shared_sample_;
    ViewTransitionState state_ = ViewTransitionState::Idle;
    ViewTransitionOutcome outcome_ = ViewTransitionOutcome::None;
    ViewTransitionSkipReason last_skip_reason_ = ViewTransitionSkipReason::None;
    ViewTransitionPseudoTree tree_;
    ResolvedViewTransition resolved_;
    Easing easing_;
    ViewTransitionEffect seed_effect_ = ViewTransitionEffect::Crossfade;
    double start_seconds_ = 0.0;
    double commit_seconds_ = 0.0;
    bool new_capture_incomplete_ = false;
    bool finishing_ = false;
    bool suppress_style_ = false;
    bool suppress_presence_ = false;
    bool awaiting_commit_ = false;
    bool capture_busy_ = false;
    bool captures_shared_ = false;
    bool full_damage_ = false;
    bool skip_redraw_ = false;
    bool old_is_composed_ = false;
    bool textures_held_ = false;
    bool shut_down_ = false;
    std::uint64_t next_id_ = 1;
    std::uint64_t counter_ = 0;
    std::uint64_t outcome_count_ = 0;
    std::uint32_t composed_frames_ = 0;

    std::vector<Pending> pending_;
    std::vector<Pending> active_;
    std::vector<
        std::pair<std::shared_ptr<detail::ViewTransitionCompletionState>, ViewTransitionSkipReason>>
        resolutions_;
};

} // namespace tessera::ui::animation
