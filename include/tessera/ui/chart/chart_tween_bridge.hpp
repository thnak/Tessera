// SPDX-License-Identifier: MIT
//
// Runtime-loop bridge for ChartTween, following src/ui/animation/loop_bridge.cpp: advance the
// tween and ask the loop for a frame only while the tween has work, so an idle chart schedules no
// wake and presents nothing.

#pragma once

#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

namespace tessera::runtime {
class RuntimeLoop;
}

namespace tessera::ui::chart {

struct ChartTweenTickResult {
    bool changed = false;    // records or line progress changed: redraw this frame
    bool keep_awake = false; // the tween still has time left: the next tick needs a wake
};

// dt is in seconds like tick_animations (the loop's fixed-step delta). request_frame() is called
// when the tween changed or must keep running; an idle tween and a zero dt never wake the loop.
ChartTweenTickResult tick_chart_tween(ChartTween& tween, runtime::RuntimeLoop& loop, double dt);

// The same for a chart surface that is not attached to a ChartSurfaceHost: advances its tween by dt
// seconds and requests a frame only while it changed or still runs. The caller then calls
// surface.update() and paints. A static surface never wakes the loop.
ChartTweenTickResult tick_chart_surface(ChartSurface& surface, runtime::RuntimeLoop& loop,
                                        double dt);

} // namespace tessera::ui::chart
