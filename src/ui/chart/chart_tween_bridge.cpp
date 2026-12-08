// SPDX-License-Identifier: MIT

#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/chart/chart_tween_bridge.hpp"

namespace tessera::ui::chart {

ChartTweenTickResult tick_chart_tween(ChartTween& tween, runtime::RuntimeLoop& loop, double dt) {
    ChartTweenTickResult result;
    result.changed = tween.advance(dt * 1000.0);
    result.keep_awake = tween.is_active();
    if (result.changed || result.keep_awake) {
        loop.request_frame();
    }
    return result;
}

ChartTweenTickResult tick_chart_surface(ChartSurface& surface, runtime::RuntimeLoop& loop,
                                        double dt) {
    ChartTweenTickResult result;
    result.changed = surface.advance(dt * 1000.0);
    result.keep_awake = surface.animating();
    if (result.changed || result.keep_awake) {
        loop.request_frame();
    }
    return result;
}

} // namespace tessera::ui::chart
