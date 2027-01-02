// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/property_dirty.hpp"
#include "tessera/ui/animation/spring_runtime.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>
#include <vector>

namespace tessera::ui::animation {
namespace {

std::string format_value(float value) {
    if (std::abs(value) < 0.00005f) {
        value = 0.0f;
    }
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    std::string result(buffer);
    while (!result.empty() && result.back() == '0') {
        result.pop_back();
    }
    if (!result.empty() && result.back() == '.') {
        result.pop_back();
    }
    return result.empty() ? "0" : result;
}

} // namespace

AnimationId SpringRuntime::start(SpringAnimationInput input) {
    Entry entry;
    entry.id = next_id_++;
    entry.target = input.target;
    entry.property = std::move(input.property);
    entry.spring = Spring(input.config);
    entry.spring.snap_to(reduced_motion_ ? input.to : input.from);
    entry.spring.set_target(input.to);
    entry.on_complete = std::move(input.on_complete);
    entries_.push_back(std::move(entry));
    return entries_.back().id;
}

bool SpringRuntime::retarget(AnimationId id, float target) {
    if (!std::isfinite(target)) {
        return false;
    }
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&](const Entry& entry) { return entry.id == id; });
    if (found == entries_.end()) {
        return false;
    }
    if (reduced_motion_) {
        found->spring.snap_to(target);
    }
    found->spring.set_target(target);
    return true;
}

AnimationTickResult SpringRuntime::tick(double dt) {
    AnimationTickResult result;
    tick_into(result, dt);
    return result;
}

void SpringRuntime::tick_into(AnimationTickResult& result, double dt) {
    // The retained form (Campaign Phase 2, P3): samples are overwritten in place over the
    // result's grown slots, so a steady spring tick allocates nothing; see
    // `AnimationRuntime::tick_into` for the slot discipline.
    result.finished.clear();
    result.dirty = Dirty::Clean;
    result.keep_awake = false;
    finished_entries_.clear();
    if (!std::isfinite(dt) || dt < 0.0) {
        result.keep_awake = !entries_.empty();
        result.samples.resize(0);
        return;
    }

    std::size_t emitted = 0;
    std::vector<std::size_t>& finished_slots = finished_slots_;
    finished_slots.clear();
    for (std::size_t slot = 0; slot < entries_.size(); ++slot) {
        Entry& entry = entries_[slot];
        const bool active = entry.spring.tick(static_cast<float>(dt));

        AnimationSample& sample = [&]() -> AnimationSample& {
            if (emitted < result.samples.size()) {
                return result.samples[emitted];
            }
            result.samples.emplace_back();
            return result.samples.back();
        }();
        ++emitted;
        sample.id = entry.id;
        sample.target = entry.target;
        sample.held = false;
        if (sample.declarations.empty()) {
            sample.declarations.emplace_back();
        }
        style::Declaration& declaration = sample.declarations.front();
        declaration.property = entry.property;
        declaration.value = format_value(entry.spring.position());
        declaration.important = false;
        declaration.offset = 0;
        // A spring drives one number, which of the longhands only `scale` reads.
        sample.individual = {};
        if (style::property_id(declaration.property) == style::PropertyId::Scale) {
            const float factor = static_cast<float>(entry.spring.position());
            sample.individual.scale = style::ScaleValue{factor, factor};
        }
        result.dirty = result.dirty | dirty_for_declarations(sample.declarations);
        sample.declarations.resize(1);

        if (!active) {
            result.finished.push_back(entry.id);
            finished_slots.push_back(slot);
        }
    }
    result.samples.resize(emitted);

    // Two-phase like AnimationRuntime::tick_into: move finished entries only after the
    // sampling loop, so no moved-from husk is ever touched (use-after-move).
    for (const std::size_t slot : finished_slots) {
        finished_entries_.push_back(std::move(entries_[slot]));
    }
    for (auto it = finished_slots.rbegin(); it != finished_slots.rend(); ++it) {
        entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(*it));
    }

    for (Entry& entry : finished_entries_) {
        if (entry.on_complete) {
            entry.on_complete(entry.id);
        }
    }
    finished_entries_.clear();

    result.keep_awake = !entries_.empty();
}

bool SpringRuntime::stop(AnimationId id) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&](const Entry& entry) { return entry.id == id; });
    if (found == entries_.end()) {
        return false;
    }
    entries_.erase(found);
    return true;
}

std::size_t SpringRuntime::stop_target(std::uint64_t target) {
    const std::size_t before = entries_.size();
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [&](const Entry& entry) { return entry.target == target; }),
                   entries_.end());
    return before - entries_.size();
}

std::vector<std::uint64_t>& SpringRuntime::targets_into(std::vector<std::uint64_t>& out) const {
    out.clear();
    for (const Entry& entry : entries_) {
        if (std::find(out.begin(), out.end(), entry.target) == out.end()) {
            out.push_back(entry.target);
        }
    }
    return out;
}

std::vector<std::uint64_t> SpringRuntime::targets() const {
    std::vector<std::uint64_t> result;
    (void)targets_into(result);
    return result;
}

void SpringRuntime::set_reduced_motion(bool enabled) {
    if (enabled && !reduced_motion_) {
        for (Entry& entry : entries_) {
            const float target = entry.spring.target();
            entry.spring.snap_to(target);
            entry.spring.set_target(target);
        }
    }
    reduced_motion_ = enabled;
}

void SpringRuntime::clear() {
    entries_.clear();
}

} // namespace tessera::ui::animation
