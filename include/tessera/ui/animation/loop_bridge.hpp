// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/timeline_player.hpp"

namespace tessera::runtime {
class RuntimeLoop;
}

namespace tessera::ui::animation {

AnimationTickResult tick_animations(AnimationRuntime& runtime, runtime::RuntimeLoop& loop,
                                    double dt);

// The retained form of `tick_animations`: ticks into the caller's retained result (see
// `AnimationRuntime::tick_into`) and requests a frame under the same wake rule. The result is
// borrowed and rewritten by the next call, so it must not be kept across one.
void tick_animations_into(AnimationRuntime& runtime, runtime::RuntimeLoop& loop,
                          AnimationTickResult& retained, double dt);

// Advances one timeline player and requests a frame while it keeps playing, plus one final
// frame on the tick it finishes. A paused, hidden or poster-held player requests nothing.
TimelineTickResult tick_timeline(TimelinePlayer& player, runtime::RuntimeLoop& loop, double dt);

} // namespace tessera::ui::animation
