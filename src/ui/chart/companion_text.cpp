// SPDX-License-Identifier: MIT

#include "chart_text_internal.hpp"
#include "tessera/ui/chart/chart_companion_text.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace tessera::ui::chart {
namespace {

using rendering::path::Rgba8;
using rendering::rhi::Rect;

constexpr std::array<std::string_view, 12> kMonths = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                                      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

std::string two(int value) {
    std::string out = std::to_string(value);
    return out.size() < 2 ? "0" + out : out;
}

std::string padded(std::int64_t value, std::size_t digits) {
    std::string out = std::to_string(value);
    return out.size() < digits ? std::string(digits - out.size(), '0') + out : out;
}

void mix(std::uint64_t& hash, std::uint64_t value) noexcept {
    for (int i = 0; i < 8; ++i) {
        hash ^= (value >> (8 * i)) & 0xFFU;
        hash *= 1099511628211ULL;
    }
}

std::uint64_t bits(float value) noexcept {
    std::uint32_t out = 0;
    std::memcpy(&out, &value, sizeof(out));
    return out;
}

} // namespace

std::uint64_t chart_text_runs_hash(std::span<const ChartTextRun> runs) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    mix(hash, runs.size());
    for (const ChartTextRun& run : runs) {
        for (const char c : run.text) {
            mix(hash, static_cast<unsigned char>(c));
        }
        mix(hash, run.text.size());
        mix(hash, bits(run.x));
        mix(hash, bits(run.y));
        mix(hash, bits(run.px));
        mix(hash, bits(run.rotation));
        mix(hash, static_cast<std::uint64_t>(run.anchor));
        mix(hash, (static_cast<std::uint64_t>(run.color.r) << 24) |
                      (static_cast<std::uint64_t>(run.color.g) << 16) |
                      (static_cast<std::uint64_t>(run.color.b) << 8) | run.color.a);
    }
    return hash;
}

ChartTextPalette companion_text_palette(bool dark) {
    ChartTextPalette p;
    p.text = dark ? Rgba8{226, 232, 240, 255} : Rgba8{15, 23, 42, 255};
    p.muted = dark ? Rgba8{148, 163, 184, 255} : Rgba8{71, 85, 105, 255};
    return p;
}

std::string_view chart_month_name(int month) noexcept {
    if (month < 1 || month > 12) {
        return {};
    }
    return kMonths[static_cast<std::size_t>(month - 1)];
}

std::string chart_time_label(tessera::time::Instant t, const tessera::time::TimeZone& zone,
                             ChartTimeUnit unit) {
    const auto local = zone.to_local(t);
    if (!local) {
        return {};
    }
    const std::string year = std::to_string(local->year());
    const std::string day =
        std::string(chart_month_name(local->month())) + " " + std::to_string(local->day());
    const std::string clock = two(local->hour()) + ":" + two(local->minute());
    const std::int64_t micro = local->local_micros() % tessera::time::kMicrosPerSecond;
    const std::int64_t frac = micro < 0 ? micro + tessera::time::kMicrosPerSecond : micro;
    switch (unit) {
    case ChartTimeUnit::Decade:
    case ChartTimeUnit::Year:
        return year;
    case ChartTimeUnit::Quarter:
        return "Q" + std::to_string((local->month() - 1) / 3 + 1) + " " + year;
    case ChartTimeUnit::Month:
        return std::string(chart_month_name(local->month())) + " " + year;
    case ChartTimeUnit::Week:
    case ChartTimeUnit::Day:
        return day;
    case ChartTimeUnit::Hour:
    case ChartTimeUnit::Minute:
        return local->hour() == 0 && local->minute() == 0 ? day : clock;
    case ChartTimeUnit::Second:
        return clock + ":" + two(local->second());
    case ChartTimeUnit::Millisecond:
        return clock + ":" + two(local->second()) + "." + padded(frac / 1000, 3);
    case ChartTimeUnit::Microsecond:
        return clock + ":" + two(local->second()) + "." + padded(frac, 6);
    }
    return {};
}

std::string chart_date_text(tessera::time::Instant t, const tessera::time::TimeZone& zone) {
    const auto local = zone.to_local(t);
    if (!local) {
        return {};
    }
    return padded(local->year(), 4) + "-" + two(local->month()) + "-" + two(local->day());
}

std::string chart_date_time_text(tessera::time::Instant t, const tessera::time::TimeZone& zone) {
    const auto local = zone.to_local(t);
    if (!local) {
        return {};
    }
    return chart_date_text(t, zone) + " " + two(local->hour()) + ":" + two(local->minute());
}

std::string chart_text_fit(const ChartTextBackend& backend, const std::string& text, float px,
                           float max_width) {
    std::string fitted = detail::fit_label(backend, text, px, true, 0, max_width);
    return backend.width(fitted, px) <= max_width ? fitted : std::string{};
}

CompanionTooltip layout_companion_tooltip(std::span<const std::string> lines,
                                          rendering::path::PointF anchor, const Rect& bounds,
                                          const ChartTextContext& context,
                                          const ChartTextPalette& palette, bool dark,
                                          float font_size) {
    CompanionTooltip tip;
    if (lines.empty() || context.backend == nullptr) {
        return tip;
    }
    const float scale = context.scale > 0.0f ? context.scale : 1.0f;
    const float px = font_size * scale;
    const float pad = 6.0f * scale;
    const float gap = 2.0f * scale;
    const float reach = 12.0f * scale;
    const float ascent = context.backend->ascent(px);
    const float line = ascent + context.backend->descent(px);
    float widest = 0.0f;
    for (const std::string& text : lines) {
        widest = std::max(widest, context.backend->width(text, px));
    }
    const float width = widest + 2.0f * pad;
    const float height = static_cast<float>(lines.size()) * line +
                         static_cast<float>(lines.size() - 1) * gap + 2.0f * pad;
    float x = anchor.x + reach;
    if (x + width > bounds.right()) {
        x = anchor.x - reach - width;
    }
    x = std::max(bounds.x, std::min(x, bounds.right() - width));
    float y = anchor.y - 0.5f * height;
    y = std::max(bounds.y, std::min(y, bounds.bottom() - height));
    tip.visible = true;
    tip.box = {x, y, width, height};
    tip.background = dark ? Rgba8{30, 41, 59, 245} : Rgba8{255, 255, 255, 245};
    tip.border = dark ? Rgba8{71, 85, 105, 255} : Rgba8{203, 213, 225, 255};
    float baseline = y + pad + ascent;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        tip.runs.push_back(chart_text_run(lines[i], px, x + pad, baseline, ChartTextAnchor::Start,
                                          i == 0 ? palette.text : palette.muted));
        baseline += line + gap;
    }
    return tip;
}

} // namespace tessera::ui::chart
