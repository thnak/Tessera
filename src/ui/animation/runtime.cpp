// SPDX-License-Identifier: MIT

#include "composition_apply.hpp"
#include "tessera/ui/animation/property_dirty.hpp"
#include "tessera/ui/animation/runtime.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace tessera::ui::animation {
namespace {

constexpr double kReducedMotionOpacityDuration = 0.12;

bool is_opacity_only(const style::KeyframeBlock& keyframes) {
    bool found = false;
    for (const style::KeyframeStep& step : keyframes.steps) {
        for (const style::Declaration& declaration : step.declarations) {
            if (declaration.property.empty()) {
                continue;
            }
            found = true;
            if (declaration.property != "opacity") {
                return false;
            }
        }
    }
    return found;
}

void apply_reduced_motion(AnimationInput& input) {
    input.timing.delay = 0.0;
    input.timing.iterations = 1.0;
    input.timing.direction = Direction::Normal;
    if (is_opacity_only(input.keyframes)) {
        input.timing.duration = std::min(input.timing.duration, kReducedMotionOpacityDuration);
    } else {
        input.timing.duration = 0.0;
    }
}

bool is_finished(const AnimationEntry& entry) {
    if (!std::isfinite(entry.timing.iterations)) {
        return false;
    }
    if (entry.timing.duration <= 0.0) {
        return entry.elapsed >= entry.timing.delay;
    }
    const double total = entry.timing.delay + entry.timing.duration * entry.timing.iterations;
    return std::isfinite(total) && entry.elapsed >= total;
}

AnimationSample sample_entry(const AnimationEntry& entry, double at,
                             const std::vector<style::PropertyRegistration>* registrations) {
    AnimationSample sample;
    sample.id = entry.id;
    sample.target = entry.target;
    sample.declarations = sample_keyframes(entry.keyframes, entry.timing, at, registrations);
    return sample;
}

} // namespace

AnimationId AnimationRuntime::start(AnimationInput input) {
    if (reduced_motion_) {
        apply_reduced_motion(input);
    }
    AnimationEntry entry;
    entry.id = next_id_++;
    entry.target = input.target;
    entry.keyframes = std::move(input.keyframes);
    entry.timing = input.timing;
    entry.on_complete = std::move(input.on_complete);
    entry.property = std::move(input.property);
    entry.paused = input.paused;
    entry.kind = input.kind;
    entry.base = std::move(input.base);
    entry.non_essential = is_non_essential_animation(entry.keyframes);
    entry.start_time = now_;
    // The boundary: a name becomes a symbol once, here, and every later match is an integer.
    entry.name_symbol = style::symbols().intern(entry.keyframes.name);
    entry.property_symbol = style::symbols().intern(entry.property);
    if (entry.kind == AnimationKind::Transition) {
        // The web's transitionrun: the transition exists, whatever its delay.
        const double total =
            entry.timing.duration > 0.0 ? entry.timing.duration * entry.timing.iterations : 0.0;
        push_event(entry, AnimationPhase::Run,
                   entry.timing.delay < 0.0 ? std::min(-entry.timing.delay, total) : 0.0, now_);
    }
    fills_.erase(std::remove_if(fills_.begin(), fills_.end(),
                                [&](const AnimationEntry& fill) {
                                    if (fill.target != entry.target) {
                                        return false;
                                    }
                                    if (!entry.keyframes.name.empty() &&
                                        fill.keyframes.name == entry.keyframes.name) {
                                        return true;
                                    }
                                    return !entry.property.empty() &&
                                           fill.property == entry.property;
                                }),
                 fills_.end());
    entries_.push_back(std::move(entry));
    return entries_.back().id;
}

AnimationTickResult AnimationRuntime::tick(double dt) {
    AnimationTickResult result;
    if (!std::isfinite(dt) || dt < 0.0) {
        result.keep_awake =
            std::any_of(entries_.begin(), entries_.end(),
                        [this](const AnimationEntry& entry) { return !frozen(entry); });
        return result;
    }

    now_ += dt;
    const std::size_t first_new_event = pending_events_.size();
    std::vector<AnimationEntry> finished;
    for (AnimationEntry& entry : entries_) {
        if (frozen(entry)) {
            continue;
        }

        entry.elapsed += dt;
        report_progress(entry);
        if (!is_finished(entry)) {
            continue;
        }

        result.finished.push_back(entry.id);
        if (entry.timing.fill == FillMode::Forwards || entry.timing.fill == FillMode::Both) {
            entry.elapsed = entry.timing.delay + entry.timing.duration * entry.timing.iterations;
        }
        finished.push_back(std::move(entry));
    }

    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [&](const AnimationEntry& entry) {
                                      return std::any_of(finished.begin(), finished.end(),
                                                         [&](const AnimationEntry& done) {
                                                             return done.id == entry.id;
                                                         });
                                  }),
                   entries_.end());

    struct FinishedCallback {
        AnimationId id = 0;
        AnimationCallback callback;
    };
    std::vector<FinishedCallback> callbacks;
    callbacks.reserve(finished.size());
    for (AnimationEntry& entry : finished) {
        const AnimationId id = entry.id;
        AnimationCallback callback = entry.on_complete;
        const double active = entry.timing.duration * entry.timing.iterations;
        push_event(entry, AnimationPhase::End, active,
                   entry.start_time + std::max(entry.timing.delay, 0.0) + active);
        if (entry.timing.fill == FillMode::Forwards || entry.timing.fill == FillMode::Both) {
            fills_.push_back(std::move(entry));
        }
        if (callback) {
            callbacks.push_back(FinishedCallback{id, std::move(callback)});
        }
    }
    // Events happened at different times inside this step (a short animation ended before a long
    // one started its second iteration): deliver them in that order, ties by start order.
    std::stable_sort(pending_events_.begin() + static_cast<std::ptrdiff_t>(first_new_event),
                     pending_events_.end(),
                     [](const AnimationEvent& lhs, const AnimationEvent& rhs) {
                         return lhs.at != rhs.at ? lhs.at < rhs.at : lhs.id < rhs.id;
                     });
    for (FinishedCallback& entry : callbacks) {
        entry.callback(entry.id);
    }

    result.samples.reserve(entries_.size() + fills_.size());
    for (const AnimationEntry& entry : entries_) {
        AnimationSample sample = sample_entry(entry, entry.elapsed, property_registrations_);
        compose_sample(result.samples, entry, sample);
        result.dirty = result.dirty | dirty_for_declarations(sample.declarations);
        result.samples.push_back(std::move(sample));
    }
    for (AnimationEntry& fill : fills_) {
        AnimationSample sample = sample_entry(fill, fill.elapsed, property_registrations_);
        compose_sample(result.samples, fill, sample);
        sample.held = fill.fill_reported;
        if (!sample.held) {
            result.dirty = result.dirty | dirty_for_declarations(sample.declarations);
            fill.fill_reported = true;
        }
        result.samples.push_back(std::move(sample));
    }

    result.keep_awake = std::any_of(entries_.begin(), entries_.end(),
                                    [this](const AnimationEntry& entry) { return !frozen(entry); });
    return result;
}

std::size_t AnimationRuntime::non_essential_active() const {
    return static_cast<std::size_t>(
        std::count_if(entries_.begin(), entries_.end(), [](const AnimationEntry& entry) {
            return entry.non_essential && !entry.paused;
        }));
}

std::size_t AnimationRuntime::suspended() const {
    if (!suspend_non_essential_) {
        return 0;
    }
    return static_cast<std::size_t>(
        std::count_if(entries_.begin(), entries_.end(), [](const AnimationEntry& entry) {
            return entry.non_essential && !entry.paused;
        }));
}

bool AnimationRuntime::pause(AnimationId id) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&](const AnimationEntry& entry) { return entry.id == id; });
    if (found == entries_.end()) {
        return false;
    }
    found->paused = true;
    return true;
}

bool AnimationRuntime::resume(AnimationId id) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&](const AnimationEntry& entry) { return entry.id == id; });
    if (found == entries_.end()) {
        return false;
    }
    found->paused = false;
    return true;
}

std::size_t AnimationRuntime::pause_target(std::uint64_t target) {
    std::size_t count = 0;
    for (AnimationEntry& entry : entries_) {
        if (entry.target == target) {
            entry.paused = true;
            ++count;
        }
    }
    return count;
}

std::size_t AnimationRuntime::pause_target_name(std::uint64_t target, style::Symbol name) {
    if (name == style::Symbol::None) {
        return 0;
    }
    std::size_t count = 0;
    for (AnimationEntry& entry : entries_) {
        if (entry.target == target && entry.name_symbol == name) {
            entry.paused = true;
            ++count;
        }
    }
    return count;
}

std::size_t AnimationRuntime::resume_target(std::uint64_t target) {
    std::size_t count = 0;
    for (AnimationEntry& entry : entries_) {
        if (entry.target == target) {
            entry.paused = false;
            ++count;
        }
    }
    return count;
}

std::size_t AnimationRuntime::resume_target_name(std::uint64_t target, style::Symbol name) {
    if (name == style::Symbol::None) {
        return 0;
    }
    std::size_t count = 0;
    for (AnimationEntry& entry : entries_) {
        if (entry.target == target && entry.name_symbol == name) {
            entry.paused = false;
            ++count;
        }
    }
    return count;
}

std::size_t AnimationRuntime::stop_target(std::uint64_t target) {
    for (const AnimationEntry& entry : entries_) {
        if (entry.target == target) {
            report_cancel(entry);
        }
    }
    const auto removed =
        std::remove_if(entries_.begin(), entries_.end(),
                       [&](const AnimationEntry& entry) { return entry.target == target; });
    const std::size_t count = static_cast<std::size_t>(entries_.end() - removed);
    entries_.erase(removed, entries_.end());

    const auto removed_fills =
        std::remove_if(fills_.begin(), fills_.end(),
                       [&](const AnimationEntry& entry) { return entry.target == target; });
    const std::size_t fill_count = static_cast<std::size_t>(fills_.end() - removed_fills);
    fills_.erase(removed_fills, fills_.end());
    return count + fill_count;
}

std::size_t AnimationRuntime::stop_target_name(std::uint64_t target, style::Symbol name) {
    if (name == style::Symbol::None) {
        return 0;
    }
    for (const AnimationEntry& entry : entries_) {
        if (entry.target == target && entry.name_symbol == name) {
            report_cancel(entry);
        }
    }
    const auto removed =
        std::remove_if(entries_.begin(), entries_.end(), [&](const AnimationEntry& entry) {
            return entry.target == target && entry.name_symbol == name;
        });
    const std::size_t count = static_cast<std::size_t>(entries_.end() - removed);
    entries_.erase(removed, entries_.end());

    const auto removed_fills =
        std::remove_if(fills_.begin(), fills_.end(), [&](const AnimationEntry& entry) {
            return entry.target == target && entry.name_symbol == name;
        });
    const std::size_t fill_count = static_cast<std::size_t>(fills_.end() - removed_fills);
    fills_.erase(removed_fills, fills_.end());
    return count + fill_count;
}

bool AnimationRuntime::restart_target_name(std::uint64_t target, style::Symbol name) {
    if (name == style::Symbol::None) {
        return false;
    }
    bool found = false;
    for (AnimationEntry& entry : entries_) {
        if (entry.target == target && entry.name_symbol == name) {
            report_cancel(entry);
            entry.elapsed = 0.0;
            entry.paused = false;
            reset_progress(entry);
            found = true;
        }
    }

    std::vector<AnimationEntry> revived;
    const auto removed = std::remove_if(fills_.begin(), fills_.end(), [&](AnimationEntry& entry) {
        if (entry.target != target || entry.name_symbol != name) {
            return false;
        }
        entry.elapsed = 0.0;
        entry.paused = false;
        reset_progress(entry);
        revived.push_back(std::move(entry));
        return true;
    });
    fills_.erase(removed, fills_.end());
    for (AnimationEntry& entry : revived) {
        entries_.push_back(std::move(entry));
    }
    return found || !revived.empty();
}

bool AnimationRuntime::restart(AnimationId id) {
    if (id == 0) {
        return false;
    }
    const auto active = std::find_if(entries_.begin(), entries_.end(),
                                     [&](const AnimationEntry& entry) { return entry.id == id; });
    if (active != entries_.end()) {
        report_cancel(*active);
        active->elapsed = 0.0;
        active->paused = false;
        reset_progress(*active);
        return true;
    }

    const auto settled = std::find_if(fills_.begin(), fills_.end(),
                                      [&](const AnimationEntry& entry) { return entry.id == id; });
    if (settled == fills_.end()) {
        return false;
    }
    settled->elapsed = 0.0;
    settled->paused = false;
    reset_progress(*settled);
    entries_.push_back(std::move(*settled));
    fills_.erase(settled);
    return true;
}

bool AnimationRuntime::stop(AnimationId id) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&](const AnimationEntry& entry) { return entry.id == id; });
    if (found != entries_.end()) {
        report_cancel(*found);
        entries_.erase(found);
        return true;
    }
    const auto settled = std::find_if(fills_.begin(), fills_.end(),
                                      [&](const AnimationEntry& entry) { return entry.id == id; });
    if (settled == fills_.end()) {
        return false;
    }
    fills_.erase(settled);
    return true;
}

std::size_t AnimationRuntime::stop_target_property(std::uint64_t target, style::Symbol property) {
    if (property == style::Symbol::None) {
        return 0;
    }
    for (const AnimationEntry& entry : entries_) {
        if (entry.target == target && entry.property_symbol == property) {
            report_cancel(entry);
        }
    }
    const auto removed =
        std::remove_if(entries_.begin(), entries_.end(), [&](const AnimationEntry& entry) {
            return entry.target == target && entry.property_symbol == property;
        });
    const std::size_t count = static_cast<std::size_t>(entries_.end() - removed);
    entries_.erase(removed, entries_.end());

    const auto removed_fills =
        std::remove_if(fills_.begin(), fills_.end(), [&](const AnimationEntry& entry) {
            return entry.target == target && entry.property_symbol == property;
        });
    const std::size_t fill_count = static_cast<std::size_t>(fills_.end() - removed_fills);
    fills_.erase(removed_fills, fills_.end());
    return count + fill_count;
}

void AnimationRuntime::clear() {
    entries_.clear();
    fills_.clear();
}

AnimationNameState AnimationRuntime::target_name_state(std::uint64_t target,
                                                       style::Symbol name) const {
    AnimationNameState state;
    if (name == style::Symbol::None) {
        return state;
    }
    for (const AnimationEntry& entry : entries_) {
        if (entry.target == target && entry.name_symbol == name) {
            ++state.active;
        }
    }
    for (const AnimationEntry& entry : fills_) {
        if (entry.target == target && entry.name_symbol == name) {
            ++state.settled;
        }
    }
    return state;
}

} // namespace tessera::ui::animation
