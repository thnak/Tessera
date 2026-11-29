// SPDX-License-Identifier: MIT
//
// Chart probing (issue #1128): nearest sample, pie label anchor, auto-fit y.

#include "tessera/ui/chart/chart_probe.hpp"

#include <cmath>
#include <cstdio>
#include <limits>

namespace {

using namespace tessera::ui::chart;

bool expect(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
    return ok;
}

// Samples at t = 0..4 s, values 0,10,20,10,0; 10 px per second, y domain [0, 20] over 100 px.
struct Fixture {
    ChartSeriesRing ring{16};
    ChartColumnMap columns{0.0, 10.0};
    ChartYMap y_map{0.0f, 20.0f, 0.0f, 100.0f};
    Fixture() {
        const float v[] = {0.0f, 10.0f, 20.0f, 10.0f, 0.0f};
        for (int i = 0; i < 5; ++i) {
            (void)ring.append({static_cast<double>(i), v[i]});
        }
    }
};

bool nearest_sample() {
    Fixture f;
    auto hit = probe_nearest_sample(f.ring, f.columns, f.y_map, 0, {21.0f, 50.0f});
    bool ok = expect(hit && hit->index == 2u, "x=21 is nearest t=2");
    ok &= expect(hit && std::fabs(hit->position.x - 20.0f) < 1e-4f &&
                     std::fabs(hit->position.y - 0.0f) < 1e-4f,
                 "position is where the raster drew it (value 20 is the top)");
    hit = probe_nearest_sample(f.ring, f.columns, f.y_map, 0, {-50.0f, 0.0f});
    ok &= expect(hit && hit->index == 0u, "left of the data picks the oldest");
    hit = probe_nearest_sample(f.ring, f.columns, f.y_map, 0, {500.0f, 0.0f});
    ok &= expect(hit && hit->index == 4u, "right of the data picks the newest");
    hit = probe_nearest_sample(f.ring, f.columns, f.y_map, 0, {15.0f, 50.0f});
    ok &= expect(hit && hit->index == 1u, "a tie goes to the older sample");
    hit = probe_nearest_sample(f.ring, f.columns, f.y_map, 10, {11.0f, 50.0f});
    ok &= expect(hit && hit->index == 2u && std::fabs(hit->position.x - 10.0f) < 1e-4f,
                 "left_column shifts pointer and result");
    ok &= expect(!probe_nearest_sample(f.ring, f.columns, f.y_map, 0, {20.0f, 90.0f}, 5.0f),
                 "a max distance rejects a far pointer");
    ok &=
        expect(probe_nearest_sample(f.ring, f.columns, f.y_map, 0, {20.0f, 3.0f}, 5.0f).has_value(),
               "and accepts a near one");
    ChartSeriesRing empty(4);
    ok &= expect(!probe_nearest_sample(empty, f.columns, f.y_map, 0, {0.0f, 0.0f}),
                 "empty ring has no hit");
    return ok;
}

bool non_finite_skipped() {
    ChartSeriesRing ring(8);
    (void)ring.append({0.0, 1.0f});
    (void)ring.append({1.0, std::numeric_limits<float>::quiet_NaN()});
    (void)ring.append({2.0, 3.0f});
    const ChartColumnMap columns{0.0, 10.0};
    const ChartYMap y_map{0.0f, 4.0f, 0.0f, 40.0f};
    const auto hit = probe_nearest_sample(ring, columns, y_map, 0, {10.0f, 0.0f});
    return expect(hit && hit->index == 0u, "the NaN sample is never the answer");
}

bool pie_anchor() {
    PieGeometry g;
    g.center = {50.0f, 50.0f};
    g.outer_radius = 40.0f;
    g.inner_radius = 20.0f;
    const float v[] = {1.0f, 1.0f, 1.0f, 1.0f};
    PieSlice s[4];
    compute_pie_slices(v, g, s);
    const auto a = pie_label_anchor(g, s[0]); // 12 to 3 o'clock, mid at 1:30
    const float r = 30.0f * std::sqrt(0.5f);
    bool ok = expect(std::fabs(a.x - (50.0f + r)) < 1e-3f && std::fabs(a.y - (50.0f - r)) < 1e-3f,
                     "mid-ring at the slice mid-angle");
    ok &= expect(pie_slice_at(g, s, a) == 0u, "the anchor lies inside its own slice");
    const auto outer = pie_label_anchor(g, s[1], 2.0f); // clamped to the outer radius
    ok &= expect(std::fabs(std::hypot(outer.x - 50.0f, outer.y - 50.0f) - 40.0f) < 1e-3f,
                 "radial clamps to the outer radius");
    return ok;
}

bool auto_fit() {
    Fixture f;
    auto r = fit_value_range(f.ring, 0.0, 4.0, 0.1f, 1.0f);
    bool ok = expect(r && std::fabs(r->min + 2.0f) < 1e-4f && std::fabs(r->max - 22.0f) < 1e-4f,
                     "extent 0..20 grows by 10% each side");
    r = fit_value_range(f.ring, 1.0, 3.0, 0.0f, 1.0f);
    ok &= expect(r && r->min == 10.0f && r->max == 20.0f, "only the window counts");
    r = fit_value_range(f.ring, 0.5, 0.9, 0.1f, 1.0f);
    ok &= expect(!r, "no sample in the window gives nothing");
    ChartSeriesRing flat(4);
    (void)flat.append({0.0, 5.0f});
    (void)flat.append({1.0, 5.0f});
    r = fit_value_range(flat, 0.0, 1.0, 0.1f, 2.0f);
    ok &= expect(r && std::fabs(r->min - 4.0f) < 1e-4f && std::fabs(r->max - 6.0f) < 1e-4f,
                 "a flat series widens to the minimum span around its value");
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok &= nearest_sample();
    ok &= non_finite_skipped();
    ok &= pie_anchor();
    ok &= auto_fit();
    std::puts(ok ? "chart-probe: ok" : "chart-probe: FAILED");
    return ok ? 0 : 1;
}
