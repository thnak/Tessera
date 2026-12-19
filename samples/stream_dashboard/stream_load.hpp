// SPDX-License-Identifier: MIT
//
// The scripted load and layout constants of the streaming dashboard, shared by the box-segment
// scene (stream_dashboard.cpp) and the ChartSurface-hosted scene (hosted_dashboard.cpp), so both
// draw the same deterministic picture data. Integer functions of the frame index only.

#pragma once

#include "stream_dashboard.hpp"
#include "tessera/rendering/rhi/geometry.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace tessera::samples::stream {
namespace load {

namespace rhi = tessera::rendering::rhi;

// The load script. Each chart updates on its own period and appends `samples` per update, so a
// frame touches one to four charts: busy frames force a full redraw, quiet ones a partial one.
struct Schedule {
    std::uint32_t period;
    std::uint32_t samples;
    std::uint32_t wave_step; // triangle-wave advance per sample
    std::uint32_t phase;
};
inline constexpr std::array<Schedule, kChartCount> kSchedule{{
    {1, 3, 3, 0},
    {2, 2, 5, 40},
    {3, 2, 7, 90},
    {5, 1, 11, 150},
}};

inline constexpr rhi::Rect kCards[kChartCount] = {
    {16.0f, 48.0f, 300.0f, 164.0f},
    {324.0f, 48.0f, 300.0f, 164.0f},
    {16.0f, 220.0f, 300.0f, 164.0f},
    {324.0f, 220.0f, 300.0f, 164.0f},
};
inline constexpr float kPad = 12.0f;
inline constexpr rhi::Rect kMeterTrack{404.0f, 10.0f, 220.0f, 12.0f};

inline constexpr rhi::Color kBackground = rhi::rgba8(11, 17, 32);
inline constexpr rhi::Color kHeader = rhi::rgba8(17, 24, 39);
inline constexpr rhi::Color kCard = rhi::rgba8(30, 41, 59);
inline constexpr rhi::Color kGrid = rhi::rgba8(51, 65, 85);
inline constexpr rhi::Color kTrack = rhi::rgba8(15, 23, 42);
inline constexpr rhi::Color kMeterOk = rhi::rgba8(34, 197, 94);
inline constexpr rhi::Color kMeterBusy = rhi::rgba8(250, 204, 21);
inline constexpr rhi::Color kSeriesColors[kChartCount][kSeriesPerChart] = {
    {rhi::rgba8(56, 189, 248), rhi::rgba8(244, 114, 182)},
    {rhi::rgba8(163, 230, 53), rhi::rgba8(251, 146, 60)},
    {rhi::rgba8(167, 139, 250), rhi::rgba8(45, 212, 191)},
    {rhi::rgba8(250, 204, 21), rhi::rgba8(248, 113, 113)},
};

inline rhi::Rect plot_for(std::size_t chart) {
    const rhi::Rect& card = kCards[chart];
    return {card.x + kPad, card.y + kPad, card.width - 2.0f * kPad, card.height - 2.0f * kPad};
}

// xorshift32: an integer generator, so the same seed is the same stream on every platform.
inline std::uint32_t next_random(std::uint32_t& state) noexcept {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

// A triangle wave in [15, 85] plus integer noise in [-5, 5], offset per series; all integer until
// the final conversion, which is exact for these magnitudes.
inline float load_value(const Schedule& schedule, std::size_t series, std::uint64_t index,
                        std::uint32_t& rng) noexcept {
    const std::uint32_t position = static_cast<std::uint32_t>(
        (index * schedule.wave_step + schedule.phase + series * 60U) % 200U);
    const std::uint32_t tri = position < 100U ? position : 200U - position;
    const std::int32_t noise = static_cast<std::int32_t>(next_random(rng) % 11U) - 5;
    const std::int32_t value = 15 + static_cast<std::int32_t>(tri * 7U / 10U) + noise;
    return static_cast<float>(std::clamp(value, 0, 100));
}

} // namespace load
} // namespace tessera::samples::stream
