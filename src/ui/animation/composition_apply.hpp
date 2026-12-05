// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/runtime.hpp"

#include <vector>

namespace tessera::ui::animation {

// Composes `entry`'s sampled declarations in place when its timing says add or accumulate. The
// underlying value of a property is the latest value an earlier sample of the same target gave it
// in this tick (animations stack in start order), else the value captured when the entry started.
// A property with no underlying value, or one that cannot be composed, stays replaced.
void compose_sample(const std::vector<AnimationSample>& earlier, const AnimationEntry& entry,
                    AnimationSample& sample);

} // namespace tessera::ui::animation
