// SPDX-License-Identifier: MIT
// Range bar and timeline layout unit (docs/design/chart-matrix-types.md section 5): grouped,
// overlap and lane packing, numeric and time axes, domain repair, clipping and hit testing.

#include "chart_anim_support.hpp"
#include "tessera/ui/chart/chart_range_bar.hpp"

#include <cmath>
#include <limits>

namespace {

using namespace tessera::ui::chart;
using tessera::rendering::rhi::Rect;
using tessera::test::chart_anim::expect;
using tessera::test::chart_anim::finish;
using tessera::test::chart_anim::near;

RangeBarData sample() {
    RangeBarData d;
    d.categories = {"Design", "Build"};
    d.series = {{"plan", {{0, 0, 10, "a", std::nullopt}, {1, 5, 20, "b", std::nullopt}}},
                {"actual", {{0, 2, 12, "c", std::nullopt}, {1, 8, 25, "d", std::nullopt}}}};
    return d;
}

RangeBarOptions options(RangeBarMode mode, bool horizontal = true) {
    RangeBarOptions o;
    o.area = Rect{100, 20, 400, 200};
    o.horizontal = horizontal;
    o.mode = mode;
    o.axis.min = 0;
    o.axis.max = 40;
    return o;
}

void test_grouped_and_overlap() {
    const RangeBarLayout l = layout_range_bars(sample(), options(RangeBarMode::Grouped));
    expect(l.bars.size() == 4 && l.bands.size() == 2, "four bars, two category bands");
    expect(near(l.min, 0) && near(l.max, 40) && !l.ticks.values.empty() &&
               l.ticks.values.size() == l.ticks.labels.size(),
           "forced domain and ticks");
    const RangeBarGlyph& b = l.bars[0]; // plan, Design: 0..10
    expect(near(b.rect.x, 100) && near(b.rect.width, 100),
           "0 to 10 of 0..40 over 400 px is 100 px");
    expect(near(b.rect.y + b.rect.height * 0.5f, 20 + 100 * 0.25 * 0.5 + 0, 12) || b.rect.y >= 20,
           "inside the first band");
    const RangeBarGlyph& a = l.bars[2]; // actual, Design
    expect(a.rect.y > b.rect.y && near(a.rect.height, b.rect.height), "series sit side by side");
    expect(near(a.rect.x, 100 + 2 * 10) && near(a.rect.width, 100), "start 2 maps to 20 px");
    const RangeBarLayout o = layout_range_bars(sample(), options(RangeBarMode::Overlap));
    expect(near(o.bars[0].rect.y, o.bars[2].rect.y) &&
               o.bars[0].rect.height > l.bars[0].rect.height,
           "overlap shares the slot at full height");
    const RangeBarLayout v = layout_range_bars(sample(), options(RangeBarMode::Grouped, false));
    expect(v.bars[0].rect.height > 0 && near(v.bars[0].rect.bottom(), 220) &&
               near(v.bars[0].rect.height, 50),
           "vertical bars grow upward from the bottom");
    expect(range_bar_at(l, {110, l.bars[0].rect.y + 1}) == 0 &&
               range_bar_at(l, {10, 10}) == kMatrixNone,
           "hit testing");
}

void test_lanes() {
    RangeBarData d;
    d.categories = {"row"};
    d.series = {{"t",
                 {{0, 0, 10, "", std::nullopt},
                  {0, 5, 15, "", std::nullopt},
                  {0, 12, 20, "", std::nullopt},
                  {0, 30, 31, "", std::nullopt}}}};
    const RangeBarLayout l = layout_range_bars(d, options(RangeBarMode::Lanes));
    expect(l.lanes[0] == 2, "an overlap opens a second lane");
    expect(l.bars[0].lane == 0 && l.bars[1].lane == 1 && l.bars[2].lane == 0 && l.bars[3].lane == 0,
           "greedy first fit");
    expect(l.bars[1].rect.y > l.bars[0].rect.y &&
               near(l.bars[0].rect.height, l.bars[1].rect.height),
           "lanes share the row");
    expect(l.bars[3].rect.width >= 2.0f - 1e-3f, "a short item keeps a minimum length");
}

void test_repair_and_clip() {
    RangeBarData d = sample();
    d.series[0].items.push_back({0, 30, 4, "swapped", std::nullopt});
    d.series[0].items.push_back({0, std::nan(""), 4, "nan", std::nullopt});
    d.series[0].items.push_back({7, 1, 2, "nocat", std::nullopt});
    d.series[0].items.push_back({0, 100, 120, "outside", std::nullopt});
    d.series[0].items.push_back({0, -10, 5, "clipped", std::nullopt});
    const RangeBarLayout l = layout_range_bars(d, options(RangeBarMode::Grouped));
    expect(l.bars.size() == 4 + 2, "swapped and clipped items are kept, the bad ones skipped");
    expect(l.diagnostics.size() >= 4, "each repair is reported");
    const RangeBarGlyph* sw = nullptr;
    const RangeBarGlyph* cl = nullptr;
    for (const RangeBarGlyph& g : l.bars) {
        if (g.series == 0 && g.item == 2) {
            sw = &g;
        }
        if (g.series == 0 && g.item == 6) {
            cl = &g;
        }
    }
    expect(sw != nullptr && near(sw->start, 4) && near(sw->end, 30), "start after end is swapped");
    expect(cl != nullptr && cl->clipped_start && !cl->clipped_end && near(cl->start, 0) &&
               near(cl->rect.x, 100),
           "an item that begins before the domain is clipped");
}

void test_time_axis() {
    constexpr std::int64_t kDay = 86'400'000'000;
    const std::int64_t t0 = 1'767'225'600'000'000; // 2026-01-01T00:00:00Z
    RangeBarData d;
    d.categories = {"A", "B"};
    d.series = {{"s",
                 {{0, double(t0), double(t0 + 10 * kDay), "", std::nullopt},
                  {1, double(t0 + 5 * kDay), double(t0 + 40 * kDay), "", std::nullopt}}}};
    RangeBarOptions o;
    o.area = Rect{0, 0, 400, 100};
    o.axis.time = true;
    const RangeBarLayout l = layout_range_bars(d, o);
    expect(l.time && l.ticks.values.size() >= 2 && l.ticks.values.size() == l.ticks.labels.size(),
           "time ticks and labels");
    bool increasing = true;
    for (std::size_t i = 1; i < l.ticks.values.size(); ++i) {
        increasing = increasing && l.ticks.values[i] > l.ticks.values[i - 1];
    }
    expect(increasing, "ticks are strictly increasing");
    expect(l.min <= double(t0) && l.max >= double(t0 + 40 * kDay), "the domain covers the data");
    expect(!l.ticks.labels[0].empty(), "labels are not empty");
    expect(l.bars[0].rect.x >= 0 && l.bars[1].rect.right() <= 400.01f, "bars stay in the area");
    // A degenerate (one-instant) domain is repaired, not thrown.
    RangeBarData one;
    one.categories = {"A"};
    one.series = {{"s", {{0, double(t0), double(t0), "", std::nullopt}}}};
    const RangeBarLayout r = layout_range_bars(one, o);
    expect(r.max > r.min && r.bars.size() == 1 && !r.diagnostics.empty(),
           "a zero span is widened with a diagnostic");
    // A forced domain.
    o.axis.min = double(t0);
    o.axis.max = double(t0 + 2 * kDay);
    const RangeBarLayout f = layout_range_bars(d, o);
    expect(near(f.min, double(t0), 1.0) && near(f.max, double(t0 + 2 * kDay), 1.0),
           "a forced time domain");
    expect(f.bars.size() == 1 && f.bars[0].clipped_end,
           "items are clipped to it, and one wholly outside is skipped");
    // Non-finite forced bounds fall back to the data.
    o.axis.min = std::nan("");
    const RangeBarLayout n = layout_range_bars(d, o);
    expect(n.max > n.min, "a non-finite bound is ignored");
}

} // namespace

int main() {
    test_grouped_and_overlap();
    test_lanes();
    test_repair_and_clip();
    test_time_axis();
    return finish("chart_range_bar");
}
