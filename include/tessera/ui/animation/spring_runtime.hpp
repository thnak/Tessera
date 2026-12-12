// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/spring.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tessera::ui::animation {

struct SpringAnimationInput {
    std::uint64_t target = 0;
    std::string property;
    float from = 0.0f;
    float to = 0.0f;
    SpringConfig config;
    AnimationCallback on_complete;
};

class SpringRuntime {
public:
    AnimationId start(SpringAnimationInput input);
    bool retarget(AnimationId id, float target);

    [[nodiscard]] AnimationTickResult tick(double dt);
    // The retained form of `tick` (see `AnimationRuntime::tick_into`): the same samples written
    // into a caller-owned result whose slots are overwritten in place, so a steady tick
    // allocates nothing. The result is borrowed and rewritten by the next call.
    void tick_into(AnimationTickResult& retained, double dt);
    bool stop(AnimationId id);
    // Drops every spring on `target` without running completion callbacks (a removed node).
    std::size_t stop_target(std::uint64_t target);
    // Distinct node ids that currently have a running spring, in first-seen order.
    [[nodiscard]] std::vector<std::uint64_t> targets() const;
    // Same list, written into a caller-owned scratch buffer (cleared first, capacity kept) so a
    // per-frame caller pays no allocation and the dedup stays linear. Returns `out` for chaining.
    std::vector<std::uint64_t>& targets_into(std::vector<std::uint64_t>& out) const;
    void clear();

    [[nodiscard]] std::size_t active() const {
        return entries_.size();
    }
    [[nodiscard]] bool empty() const {
        return entries_.empty();
    }
    // Turning reduced motion on snaps running springs to their targets; they settle on the next
    // tick. Setting the current value again is a no-op.
    void set_reduced_motion(bool enabled);
    [[nodiscard]] bool reduced_motion() const {
        return reduced_motion_;
    }

private:
    struct Entry {
        AnimationId id = 0;
        std::uint64_t target = 0;
        std::string property;
        Spring spring;
        AnimationCallback on_complete;
    };

    std::vector<Entry> entries_;
    // Retained tick scratch: the entries that settled this tick, cleared at every tick start
    // (never shrunk), so a steady tick allocates nothing for it.
    std::vector<Entry> finished_entries_;
    std::vector<std::size_t> finished_slots_;  // tick scratch: indices settled this tick
    AnimationId next_id_ = 1;
    bool reduced_motion_ = false;
};

} // namespace tessera::ui::animation
