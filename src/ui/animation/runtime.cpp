// SPDX-License-Identifier: MIT

#include "composition_apply.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/ui/animation/property_dirty.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <algorithm>
#include <cmath>
#include <span>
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
            // `visibility` and `display` only delimit the fade they accompany; dropping their
            // duration would hide the node before a reduced-motion opacity fade could show.
            if (declaration.property != "opacity" && declaration.property != "visibility" &&
                declaration.property != "display") {
                return false;
            }
        }
    }
    return found;
}

// A restart of a scroll-driven entry keeps its timeline binding: the next tick re-derives the
// elapsed time from the current progress (the `elapsed = 0` every restart path writes is
// overwritten by that derive), so this only re-stamps the epoch the entry last sampled at —
// otherwise the first post-restart tick would report a wake for a progress that did not move
// after the restart (docs/design/animation-runtime/ section 18).
void reset_scroll_epoch(AnimationEntry& entry) {
    if (entry.timeline != nullptr) {
        entry.timeline_epoch = entry.timeline->epoch();
        entry.timeline_moved = false;
        entry.timeline_progress = range_progress(*entry.timeline, entry.view_range, entry.range);
    }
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

// The tick's sampling helpers (earlier-count, sample cache, slot emission) and the tick
// itself live in runtime_tick.cpp, split out when the retained tick_into pushed this file
// past the size limit.

} // namespace

AnimationId AnimationRuntime::start(AnimationInput input) {
    if (reduced_motion_) {
        apply_reduced_motion(input);
    }
    // Normalize every keyframe declaration once, here, into its self-contained typed value (scalar,
    // inline colour/keyword/aggregate), so sampling and paint capture never re-parse the text.
    for (style::KeyframeStep& step : input.keyframes.steps) {
        for (style::Declaration& declaration : step.declarations) {
            const style::PropertyId id = style::property_id(declaration.property);
            declaration.typed = id == style::PropertyId::Count
                                    ? style::ComputedValue{}
                                    : style::parse_inline_typed_value(id, declaration.value)
                                          .value_or(style::ComputedValue{});
        }
    }
    for (style::Declaration& declaration : input.base) {
        const style::PropertyId id = style::property_id(declaration.property);
        declaration.typed = id == style::PropertyId::Count
                                ? style::ComputedValue{}
                                : style::parse_inline_typed_value(id, declaration.value)
                                      .value_or(style::ComputedValue{});
    }
    AnimationEntry entry;
    entry.id = next_id_++;
    entry.target = input.target;
    entry.keyframes = std::move(input.keyframes);
    entry.timing = input.timing;
    entry.timeline = input.timeline;
    entry.range = input.range;
    entry.view_range = input.view_range;
    entry.silent = input.silent;
    if (entry.timeline != nullptr) {
        entry.timeline_epoch = entry.timeline->epoch();
        entry.timeline_progress = range_progress(*entry.timeline, entry.view_range, entry.range);
    }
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

std::size_t AnimationRuntime::non_essential_active() const {
    return static_cast<std::size_t>(
        std::count_if(entries_.begin(), entries_.end(), [](const AnimationEntry& entry) {
            return entry.non_essential && !entry.paused;
        }));
}

bool AnimationRuntime::set_unseen(UnseenTest test, void* context) {
    bool shown_again = false;
    for (AnimationEntry& entry : entries_) {
        if (entry.timeline != nullptr || std::isfinite(entry.timing.iterations)) {
            continue; // a finite or scroll-driven entry stops waking the loop by itself
        }
        const bool unseen = test(context, entry);
        shown_again = shown_again || (entry.unseen && !unseen && !entry.paused);
        entry.unseen = unseen;
    }
    return shown_again;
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
            reset_scroll_epoch(entry);
            clear_cache(entry);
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
        reset_scroll_epoch(entry);
        clear_cache(entry);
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
        reset_scroll_epoch(*active);
        clear_cache(*active);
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
    reset_scroll_epoch(*settled);
    clear_cache(*settled);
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
