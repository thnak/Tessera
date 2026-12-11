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

// Advances one timeline player and requests a frame while it keeps playing, plus one final
// frame on the tick it finishes. A paused, hidden or poster-held player requests nothing.
TimelineTickResult tick_timeline(TimelinePlayer& player, runtime::RuntimeLoop& loop, double dt);

} // namespace tessera::ui::animation
