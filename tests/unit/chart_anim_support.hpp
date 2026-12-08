// SPDX-License-Identifier: MIT
//
// Shared fixtures of the line, pie and hover animation tests (chart_line_anim, chart_pie_anim,
// chart_hover): a failure counter, a rasterizer that keeps the shapes it was asked to draw (so
// tests compare scenes, not pixels) and a shape fingerprint. Explicit dt everywhere, no wall clock.

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <cmath>
#include <cstdio>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

namespace tessera::test::chart_anim {

namespace path = tessera::rendering::path;
namespace chart = tessera::ui::chart;

inline int g_failures = 0;

inline void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

inline bool near(double a, double b, double tol = 1e-3) {
    return std::fabs(a - b) <= tol;
}

inline int finish(const char* name) {
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("%s: ok\n", name);
    return 0;
}

// Appends every shape of every rasterize call since clear(), in call order.
class RecordingRasterizer final : public path::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "recording";
    }
    [[nodiscard]] std::expected<path::RasterStats, path::RasterError>
    rasterize(std::span<const path::PathShape> shapes, const path::RasterTarget&) override {
        ++calls;
        drawn.insert(drawn.end(), shapes.begin(), shapes.end());
        return path::RasterStats{static_cast<std::uint32_t>(shapes.size())};
    }
    void clear() {
        drawn.clear();
    }
    int calls = 0;
    std::vector<path::PathShape> drawn;
};

// Every coordinate and colour of the shapes, so two scenes compare exactly.
inline std::vector<float> fingerprint(const std::vector<path::PathShape>& shapes) {
    std::vector<float> out;
    for (const path::PathShape& s : shapes) {
        out.push_back(-1.0f);
        if (s.paint.fill.has_value()) {
            out.insert(out.end(),
                       {static_cast<float>(s.paint.fill->r), static_cast<float>(s.paint.fill->g),
                        static_cast<float>(s.paint.fill->b), static_cast<float>(s.paint.fill->a)});
        }
        for (const path::PathSegment& seg : s.path.segments) {
            out.insert(out.end(), {static_cast<float>(seg.kind), seg.p0.x, seg.p0.y, seg.p1.x,
                                   seg.p1.y, seg.p2.x, seg.p2.y});
        }
    }
    return out;
}

// Linear easing, 1 s initial draw, no stagger, 0.5 s update, 150 ms hover: exact fractions.
inline chart::ChartAnimationOptions linear_animations() {
    chart::ChartAnimationOptions a;
    a.enabled = true;
    a.easing = {};
    a.speed_ms = 1000.0;
    a.gradually = false;
    a.dynamic_speed_ms = 500.0;
    return a;
}

} // namespace tessera::test::chart_anim
