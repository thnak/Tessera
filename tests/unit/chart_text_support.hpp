// SPDX-License-Identifier: MIT
//
// Shared fixtures of the chart text tests: a deterministic block-font ChartTextBackend (every code
// point is 0.6 em wide, ascent 0.8 em, descent 0.2 em, ink is a solid block) and small helpers.

#pragma once

#include "chart_fill_support.hpp"
#include "tessera/ui/chart/chart_text.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::test::chart_text {

namespace chart = tessera::ui::chart;
using tessera::test::chart_fill::expect;
using tessera::test::chart_fill::g_failures;
using tessera::test::chart_fill::near;

class BlockBackend final : public chart::ChartTextBackend {
public:
    [[nodiscard]] float width(std::string_view utf8, float px) const override {
        return 0.6f * px * static_cast<float>(chart::chart_utf8_length(utf8));
    }
    [[nodiscard]] float ascent(float px) const override {
        return 0.8f * px;
    }
    [[nodiscard]] float descent(float px) const override {
        return 0.2f * px;
    }
    [[nodiscard]] chart::ChartTextBitmap rasterize(std::string_view utf8, float px) const override {
        chart::ChartTextBitmap b;
        if (utf8.find_first_not_of(' ') == std::string_view::npos) {
            return b;
        }
        b.width = static_cast<std::uint32_t>(std::ceil(width(utf8, px)));
        b.height = static_cast<std::uint32_t>(std::ceil(px));
        b.origin_x = 0;
        b.origin_y = static_cast<std::int32_t>(std::ceil(0.8f * px));
        b.coverage.assign(static_cast<std::size_t>(b.width) * b.height, 255);
        return b;
    }
};

inline bool same_run(const chart::ChartTextRun& a, const chart::ChartTextRun& b) {
    return a.text == b.text && a.x == b.x && a.y == b.y && a.px == b.px && a.anchor == b.anchor &&
           a.rotation == b.rotation && a.color.r == b.color.r && a.color.g == b.color.g &&
           a.color.b == b.color.b && a.color.a == b.color.a;
}

inline bool same_runs(const std::vector<chart::ChartTextRun>& a,
                      const std::vector<chart::ChartTextRun>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (!same_run(a[i], b[i])) {
            return false;
        }
    }
    return true;
}

// The first run whose text is `text`, or nullptr.
inline const chart::ChartTextRun* find_run(const std::vector<chart::ChartTextRun>& runs,
                                           std::string_view text) {
    for (const chart::ChartTextRun& r : runs) {
        if (r.text == text) {
            return &r;
        }
    }
    return nullptr;
}

} // namespace tessera::test::chart_text
