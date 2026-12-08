// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_states.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {
namespace {

float clamp01(float v) noexcept {
    if (!std::isfinite(v)) {
        return 0.0f;
    }
    return std::clamp(v, 0.0f, 1.0f);
}

std::uint8_t mix_channel(std::uint8_t c, float target, float amount) noexcept {
    const float v = static_cast<float>(c) + (target - static_cast<float>(c)) * amount;
    return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0f, 255.0f)));
}

} // namespace

float chart_state_tint(const ChartStateStyle& style, float strength) noexcept {
    if (style.filter == ChartStateFilter::None || !std::isfinite(style.value)) {
        return 0.0f;
    }
    const float amount = clamp01(style.value) * clamp01(strength);
    return style.filter == ChartStateFilter::Lighten ? amount : -amount;
}

rendering::path::Rgba8 chart_apply_tint(rendering::path::Rgba8 color, float tint) noexcept {
    if (!(std::fabs(tint) > 0.0f) || !std::isfinite(tint)) {
        return color;
    }
    const float amount = std::min(std::fabs(tint), 1.0f);
    const float target = tint > 0.0f ? 255.0f : 0.0f;
    color.r = mix_channel(color.r, target, amount);
    color.g = mix_channel(color.g, target, amount);
    color.b = mix_channel(color.b, target, amount);
    return color;
}

float chart_state_dim(const ChartStateStyle& style, float strength) noexcept {
    const float dim = std::isfinite(style.dim_others) ? clamp01(style.dim_others) : 1.0f;
    return 1.0f + (dim - 1.0f) * clamp01(strength);
}

bool ChartSelection::toggle(std::size_t key, bool allow_multiple) {
    const auto at = std::ranges::lower_bound(keys_, key);
    const bool present = at != keys_.end() && *at == key;
    if (present) {
        if (allow_multiple) {
            keys_.erase(at);
        } else {
            keys_.clear();
        }
        return true;
    }
    if (!allow_multiple) {
        keys_.assign(1, key);
        return true;
    }
    keys_.insert(at, key);
    return true;
}

bool ChartSelection::set(std::vector<std::size_t> keys) {
    std::ranges::sort(keys);
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    if (keys == keys_) {
        return false;
    }
    keys_ = std::move(keys);
    return true;
}

bool ChartSelection::clear() {
    const bool had = !keys_.empty();
    keys_.clear();
    return had;
}

bool ChartSelection::contains(std::size_t key) const noexcept {
    return std::ranges::binary_search(keys_, key);
}

} // namespace tessera::ui::chart
