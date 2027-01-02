// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/view_transition.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>

namespace tessera::ui::animation {

namespace detail {
struct ViewTransitionCompletionState {
    bool resolved = false;
    ViewTransitionSkipReason reason = ViewTransitionSkipReason::None;
    std::vector<std::function<void()>> callbacks;
};
} // namespace detail

namespace {

using StatePtr = std::shared_ptr<detail::ViewTransitionCompletionState>;

// Reduced-motion crossfade is capped at 120 ms (spec section 9).
constexpr float kReducedCrossfadeMs = 120.0f;

} // namespace

struct ViewTransitionController::Pending {
    std::uint64_t id = 0;
    std::function<void()> update;
    ViewTransitionSpec spec;
    StatePtr ready;
    StatePtr finished;
    bool user_skip = false;
};

bool ViewTransitionCompletion::resolved() const {
    return state_ != nullptr && state_->resolved;
}

ViewTransitionSkipReason ViewTransitionCompletion::reason() const {
    return state_ != nullptr ? state_->reason : ViewTransitionSkipReason::None;
}

void ViewTransitionCompletion::then(std::function<void()> callback) const {
    if (state_ == nullptr) {
        return;
    }
    if (state_->resolved) {
        callback();
        return;
    }
    state_->callbacks.push_back(std::move(callback));
}

void ViewTransitionHandle::skip() const {
    if (owner_ != nullptr) {
        owner_->skip_id(id_);
    }
}

ViewTransitionController::ViewTransitionController(ViewTransitionTextures* textures)
    : textures_(textures) {}

ViewTransitionController::~ViewTransitionController() {
    shutdown();
}

void ViewTransitionController::set_environment(const ViewTransitionEnvironment& env) {
    const bool geometry_changed = env.width != env_.width || env.height != env_.height ||
                                  env.dpi_scale != env_.dpi_scale ||
                                  env.fold_posture != env_.fold_posture;
    env_ = env;
    if (state_ != ViewTransitionState::Composing) {
        return;
    }
    // Hidden, occluded, minimized, resized, DPI-changed or fold-posture-changed: skip, never pause,
    // so a stale-size image is never kept (section 8). Fold posture maps to `resize` because the
    // hinge changes the effective window shape.
    if (!env_.visible || env_.occluded || env_.minimized) {
        end_active(ViewTransitionSkipReason::Hidden, false);
    } else if (geometry_changed) {
        end_active(ViewTransitionSkipReason::Resize, false);
    }
}

ViewTransitionHandle ViewTransitionController::start(std::function<void()> update,
                                                     const ViewTransitionSpec& spec) {
    Pending pending;
    pending.id = next_id_++;
    pending.update = std::move(update);
    pending.spec = spec;
    pending.ready = std::make_shared<detail::ViewTransitionCompletionState>();
    pending.finished = std::make_shared<detail::ViewTransitionCompletionState>();
    ViewTransitionHandle handle;
    handle.ready = ViewTransitionCompletion(pending.ready);
    handle.finished = ViewTransitionCompletion(pending.finished);
    handle.owner_ = this;
    handle.id_ = pending.id;
    if (!shut_down_) {
        pending_.push_back(std::move(pending));
    }
    return handle;
}

void ViewTransitionController::skip() {
    for (auto& p : pending_) {
        p.user_skip = true;
    }
    if (state_ == ViewTransitionState::Composing) {
        end_active(ViewTransitionSkipReason::UserSkip, false);
    }
}

void ViewTransitionController::abort(ViewTransitionSkipReason reason) {
    if (state_ == ViewTransitionState::Composing) {
        end_active(reason, false);
    }
}

void ViewTransitionController::skip_id(std::uint64_t id) {
    for (auto& p : pending_) {
        if (p.id == id) {
            p.user_skip = true;
            return;
        }
    }
    for (const auto& a : active_) {
        if (a.id == id) {
            end_active(ViewTransitionSkipReason::UserSkip, false);
            return;
        }
    }
}

void ViewTransitionController::shutdown() {
    shut_down_ = true;
    if (textures_held_ && textures_ != nullptr) {
        textures_->release();
    }
    textures_held_ = false;
    pending_.clear();
    active_.clear();
    resolutions_.clear();
    tree_ = {};
    shared_plan_ = {};
    shared_sample_ = {};
    shared_old_snapshot_ = {};
    state_ = ViewTransitionState::Idle;
    awaiting_commit_ = false;
}

ViewTransitionSkipReason
ViewTransitionController::policy_skip(const ViewTransitionSpec& spec) const {
    if (!env_.visible || env_.occluded || env_.minimized) {
        return ViewTransitionSkipReason::Hidden;
    }
    if (env_.battery_saver) {
        return ViewTransitionSkipReason::LowPower;
    }
    if (env_.reduced_motion && spec.reduced_motion == ViewTransitionReducedMotion::Skip) {
        return ViewTransitionSkipReason::ReducedMotion;
    }
    const std::uint64_t bytes = view_transition_texture_bytes(env_);
    if (bytes == 0 || bytes > env_.max_texture_bytes) {
        return ViewTransitionSkipReason::Budget;
    }
    return ViewTransitionSkipReason::None;
}

void ViewTransitionController::queue_resolve(const StatePtr& state,
                                             ViewTransitionSkipReason reason) {
    if (state != nullptr && !state->resolved) {
        resolutions_.emplace_back(state, reason);
    }
}

void ViewTransitionController::drain() {
    // Callbacks may start or skip transitions, so take the list before running anything.
    while (!resolutions_.empty()) {
        auto batch = std::move(resolutions_);
        resolutions_.clear();
        for (auto& [state, reason] : batch) {
            if (state->resolved) {
                continue;
            }
            state->resolved = true;
            state->reason = reason;
            auto callbacks = std::move(state->callbacks);
            for (auto& callback : callbacks) {
                callback();
            }
        }
    }
}

void ViewTransitionController::end_active(ViewTransitionSkipReason reason, bool normal) {
    const bool was_composing = state_ == ViewTransitionState::Composing;
    if (textures_held_ && textures_ != nullptr) {
        textures_->release();
    }
    textures_held_ = false;
    for (const auto& a : active_) {
        queue_resolve(a.ready, reason);
        queue_resolve(a.finished, reason);
    }
    active_.clear();
    state_ = ViewTransitionState::Idle;
    finishing_ = false;
    tree_ = {};
    shared_plan_ = {};
    shared_sample_ = {};
    shared_old_snapshot_ = {};
    awaiting_commit_ = false;
    outcome_ = normal ? ViewTransitionOutcome::Finished : ViewTransitionOutcome::Skipped;
    ++outcome_count_;
    last_skip_reason_ = reason;
    // A skip ends a composed window image: the new UI must be drawn directly.
    skip_redraw_ = skip_redraw_ || (was_composing && !normal);
    if (!normal && reason != ViewTransitionSkipReason::None && diagnostics_.on_skip != nullptr) {
        diagnostics_.on_skip(diagnostics_.context, reason, view_transition_texture_bytes(env_),
                             env_.max_texture_bytes);
    }
}

bool ViewTransitionController::begin_update(double now) {
    (void)now;
    if (pending_.empty() || capture_busy_) {
        return false;
    }
    old_is_composed_ = false;
    if (state_ == ViewTransitionState::Composing) {
        // Interruption: the composed output becomes the old image; the running one ends now.
        end_active(ViewTransitionSkipReason::Interrupted, false);
        old_is_composed_ = true;
    }
    active_ = std::move(pending_);
    pending_.clear();
    const ViewTransitionSpec spec = active_.back().spec;
    active_spec_ = spec;
    bool user_skip = false;
    for (const auto& p : active_) {
        user_skip = user_skip || p.user_skip;
    }

    ViewTransitionSkipReason skip_reason =
        user_skip ? ViewTransitionSkipReason::UserSkip : policy_skip(spec);
    state_ = ViewTransitionState::Capturing;
    shared_old_snapshot_ = {};
    captures_shared_ = skip_reason == ViewTransitionSkipReason::None && spec.shared_elements &&
                       !env_.low_power && shared_capture_.capture != nullptr;
    if (captures_shared_) {
        shared_capture_.capture(shared_capture_.context, shared_old_snapshot_);
    }
    if (skip_reason == ViewTransitionSkipReason::None && textures_ != nullptr) {
        const auto px_w = static_cast<std::uint32_t>(std::llround(env_.width * env_.dpi_scale));
        const auto px_h = static_cast<std::uint32_t>(std::llround(env_.height * env_.dpi_scale));
        if (textures_->acquire(px_w, px_h)) {
            textures_held_ = true;
        } else {
            skip_reason = ViewTransitionSkipReason::Budget;
        }
    }
    if (skip_reason == ViewTransitionSkipReason::None && hooks_.capture_old != nullptr) {
        // The host renders the old root image (named subtrees omitted) and every admitted group's
        // old snapshot before the update changes the scene.
        hooks_.capture_old(hooks_.context);
    }

    state_ = ViewTransitionState::Updating;
    suppress_style_ = true;
    std::exception_ptr failure;
    bool ran_update = false;
    for (auto& p : active_) {
        try {
            if (p.update) {
                ran_update = true;
                p.update();
            }
        } catch (...) {
            if (!failure) {
                failure = std::current_exception();
            }
        }
    }
    suppress_style_ = false;
    if (ran_update) {
        suppress_presence_ = true;
    }
    if (failure) {
        skip_reason = ViewTransitionSkipReason::Error;
    }
    if (skip_reason != ViewTransitionSkipReason::None) {
        shared_plan_ = {};
        end_active(skip_reason, false);
        drain();
        if (failure) {
            std::rethrow_exception(failure);
        }
        return true;
    }
    awaiting_commit_ = true;
    return true;
}

void ViewTransitionController::commit_update(double now) {
    if (!awaiting_commit_) {
        return;
    }
    awaiting_commit_ = false;
    shared_plan_ = {};
    if (captures_shared_ && shared_capture_.capture != nullptr) {
        SharedElementSnapshot new_snapshot;
        shared_capture_.capture(shared_capture_.context, new_snapshot);
        SharedElementPairOptions pair_options;
        pair_options.max_shared_elements = env_.max_shared_elements;
        pair_options.window_width = env_.width;
        pair_options.window_height = env_.height;
        pair_options.diagnostics = shared_capture_.diagnostics;
        shared_plan_ = pair_shared_elements(shared_old_snapshot_, new_snapshot, pair_options);
    }
    new_capture_incomplete_ = false;
    commit_seconds_ = now;
    if (hooks_.capture_new != nullptr) {
        // The host has styled/laid out the new UI; it renders the new root image (group nodes
        // omitted) and each group's new snapshot now that the plan is known.
        hooks_.capture_new(hooks_.context);
    }
    ViewTransitionOrigin origin = active_spec_.origin;
    resolved_ = {};
    resolved_.effect = active_spec_.effect;
    resolved_.wipe_direction = active_spec_.wipe_direction;
    resolved_.reverse = active_spec_.reverse;
    resolved_.width = env_.width;
    resolved_.height = env_.height;
    resolved_.duration_ms = active_spec_.duration_ms;
    easing_ = active_spec_.easing;
    if (env_.reduced_motion) {
        resolved_.effect = ViewTransitionEffect::Crossfade;
        resolved_.duration_ms = std::min(resolved_.duration_ms, kReducedCrossfadeMs);
    }
    if (env_.low_power) {
        // Low power drops shared names and runs the root effect as a crossfade.
        resolved_.effect = ViewTransitionEffect::Crossfade;
    }
    if (origin.kind == ViewTransitionOriginKind::Point) {
        resolved_.origin_x = origin.x;
        resolved_.origin_y = origin.y;
    } else if (origin.kind == ViewTransitionOriginKind::Pointer && env_.has_pointer) {
        resolved_.origin_x = env_.pointer_x;
        resolved_.origin_y = env_.pointer_y;
    } else {
        resolved_.origin_x = env_.width * 0.5f;
        resolved_.origin_y = env_.height * 0.5f;
    }
    seed_effect_ = resolved_.effect;
    ++counter_;
    composed_frames_ = 0;
    start_seconds_ = now;
    finishing_ = false;
    state_ = ViewTransitionState::Composing;
    outcome_ = ViewTransitionOutcome::None;
    compose(now);
    for (const auto& a : active_) {
        queue_resolve(a.ready, ViewTransitionSkipReason::None);
    }
    drain();
}

void ViewTransitionController::begin(double now) {
    if (begin_update(now)) {
        commit_update(now);
    }
}

void ViewTransitionController::compose(double now) {
    float t = 1.0f;
    const double elapsed_ms = std::max(0.0, (now - start_seconds_) * 1000.0);
    if (resolved_.duration_ms > 0.0f) {
        t = static_cast<float>(std::clamp(elapsed_ms / resolved_.duration_ms, 0.0, 1.0));
    }
    const float progress = std::clamp(ease(easing_, t), 0.0f, 1.0f);
    tree_ = sample_view_transition_tree(resolved_, t >= 1.0f ? 1.0f : progress);
    tree_.vars.elapsed_ms = resolved_.duration_ms > 0.0f ? elapsed_ms : 0.0;
    SharedElementSampleOptions shared_options;
    shared_options.progress = t >= 1.0f ? 1.0f : progress;
    shared_options.reduced_motion = env_.reduced_motion;
    shared_options.low_power = env_.low_power;
    sample_shared_elements_into(shared_plan_, shared_options, shared_sample_);
    ++composed_frames_;
    full_damage_ = true;
    // The tick that composes progress 1 is the last frame; the next tick finishes.
    finishing_ = t >= 1.0f;
}

void ViewTransitionController::tick(double now_seconds) {
    if (shut_down_) {
        return;
    }
    full_damage_ = skip_redraw_;
    skip_redraw_ = false;
    try {
        if (!pending_.empty() && !capture_busy_) {
            begin_update(now_seconds);
            if (awaiting_commit_) {
                commit_update(now_seconds);
            }
        } else if (state_ == ViewTransitionState::Composing) {
            if (finishing_) {
                end_active(ViewTransitionSkipReason::None, true);
                // The window shows the new image captured at the start; the live UI may have
                // moved on since (a measured size, a decoded picture), so draw it once.
                full_damage_ = true;
            } else {
                if (new_capture_incomplete_) {
                    hold_for_new_capture(now_seconds);
                }
                compose(now_seconds);
            }
        }
    } catch (...) {
        drain();
        throw;
    }
    drain();
}

// A decode slower than this animates with its stand-in: a late transition reads as a dead click.
void ViewTransitionController::hold_for_new_capture(double now) {
    constexpr double kMaxWaitSeconds = 0.3;
    if (now - commit_seconds_ > kMaxWaitSeconds) {
        new_capture_incomplete_ = false;
        return;
    }
    start_seconds_ = now;
    if (!capture_busy_ && hooks_.capture_new != nullptr) {
        new_capture_incomplete_ = false;
        hooks_.capture_new(hooks_.context);
    }
}

std::uint32_t ViewTransitionController::seed() const {
    // FNV-1a over the counter bytes and the effect id: no wall clock, no random source.
    std::uint32_t hash = 2166136261u;
    auto mix = [&hash](std::uint8_t byte) {
        hash ^= byte;
        hash *= 16777619u;
    };
    for (int shift = 0; shift < 64; shift += 8) {
        mix(static_cast<std::uint8_t>((counter_ >> shift) & 0xffu));
    }
    mix(static_cast<std::uint8_t>(seed_effect_));
    return hash;
}

} // namespace tessera::ui::animation
