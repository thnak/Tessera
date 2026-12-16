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
    const bool resized =
        env.width != env_.width || env.height != env_.height || env.dpi_scale != env_.dpi_scale;
    env_ = env;
    if (state_ != ViewTransitionState::Composing) {
        return;
    }
    // Hidden or resized: skip, never pause, so a stale-size image is never kept (section 8).
    if (!env_.visible) {
        end_active(ViewTransitionSkipReason::Hidden, false);
    } else if (resized) {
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
    state_ = ViewTransitionState::Idle;
}

ViewTransitionSkipReason
ViewTransitionController::policy_skip(const ViewTransitionSpec& spec) const {
    if (!env_.visible) {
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
    outcome_ = normal ? ViewTransitionOutcome::Finished : ViewTransitionOutcome::Skipped;
    ++outcome_count_;
    last_skip_reason_ = reason;
    // A skip ends a composed window image: the new UI must be drawn directly.
    skip_redraw_ = skip_redraw_ || (was_composing && !normal);
}

void ViewTransitionController::begin(double now) {
    old_is_composed_ = false;
    if (state_ == ViewTransitionState::Composing) {
        // Interruption: the composed output becomes the old image; the running one ends now.
        end_active(ViewTransitionSkipReason::Interrupted, false);
        old_is_composed_ = true;
    }
    std::vector<Pending> batch = std::move(pending_);
    pending_.clear();
    const ViewTransitionSpec spec = batch.back().spec;
    bool user_skip = false;
    for (const auto& p : batch) {
        user_skip = user_skip || p.user_skip;
    }

    ViewTransitionSkipReason skip_reason =
        user_skip ? ViewTransitionSkipReason::UserSkip : policy_skip(spec);
    state_ = ViewTransitionState::Capturing;
    if (skip_reason == ViewTransitionSkipReason::None && textures_ != nullptr) {
        const auto px_w = static_cast<std::uint32_t>(std::llround(env_.width * env_.dpi_scale));
        const auto px_h = static_cast<std::uint32_t>(std::llround(env_.height * env_.dpi_scale));
        if (textures_->acquire(px_w, px_h)) {
            textures_held_ = true;
        } else {
            skip_reason = ViewTransitionSkipReason::Budget;
        }
    }

    state_ = ViewTransitionState::Updating;
    suppress_style_ = true;
    std::exception_ptr failure;
    for (auto& p : batch) {
        try {
            if (p.update) {
                p.update();
            }
        } catch (...) {
            if (!failure) {
                failure = std::current_exception();
            }
        }
    }
    suppress_style_ = false;
    if (failure) {
        skip_reason = ViewTransitionSkipReason::Error;
    }

    active_ = std::move(batch);
    if (skip_reason != ViewTransitionSkipReason::None) {
        end_active(skip_reason, false);
        if (failure) {
            drain();
            std::rethrow_exception(failure);
        }
        return;
    }

    ViewTransitionOrigin origin = spec.origin;
    resolved_ = {};
    resolved_.effect = spec.effect;
    resolved_.wipe_direction = spec.wipe_direction;
    resolved_.width = env_.width;
    resolved_.height = env_.height;
    resolved_.duration_ms = spec.duration_ms;
    easing_ = spec.easing;
    if (env_.reduced_motion) {
        resolved_.effect = ViewTransitionEffect::Crossfade;
        resolved_.duration_ms = std::min(resolved_.duration_ms, kReducedCrossfadeMs);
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
}

void ViewTransitionController::compose(double now) {
    float t = 1.0f;
    if (resolved_.duration_ms > 0.0f) {
        const double elapsed_ms = (now - start_seconds_) * 1000.0;
        t = static_cast<float>(std::clamp(elapsed_ms / resolved_.duration_ms, 0.0, 1.0));
    }
    const float progress = std::clamp(ease(easing_, t), 0.0f, 1.0f);
    tree_ = sample_view_transition_tree(resolved_, t >= 1.0f ? 1.0f : progress);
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
        if (!pending_.empty()) {
            begin(now_seconds);
        } else if (state_ == ViewTransitionState::Composing) {
            if (finishing_) {
                end_active(ViewTransitionSkipReason::None, true);
            } else {
                compose(now_seconds);
            }
        }
    } catch (...) {
        drain();
        throw;
    }
    drain();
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
