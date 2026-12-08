// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_empty_state.hpp"

#include <cmath>

namespace tessera::ui::chart {

float chart_loading_pulse(double phase_ms, double period_ms, bool reduced_motion) noexcept {
    constexpr float kLow = 0.35f;
    constexpr float kHigh = 0.75f;
    if (reduced_motion || !(period_ms > 0.0) || !std::isfinite(phase_ms) ||
        !std::isfinite(period_ms)) {
        return 0.5f * (kLow + kHigh);
    }
    double f = std::fmod(phase_ms, period_ms) / period_ms; // 0..1
    if (f < 0.0) {
        f += 1.0;
    }
    const double tri = f < 0.5 ? f * 2.0 : (1.0 - f) * 2.0; // 0 up to 1 and back
    return kLow + static_cast<float>(tri) * (kHigh - kLow);
}

} // namespace tessera::ui::chart
