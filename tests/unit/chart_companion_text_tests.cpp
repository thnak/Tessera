// SPDX-License-Identifier: MIT
//
// Shared text units of the companion charts (chart_companion_text.hpp): zone-aware time labels,
// the date helpers, ellipsis fitting, the run hash, the palette and the tooltip layout. A block
// font (every code point 0.6 em wide) makes every width exact.

#include "chart_text_support.hpp"
#include "tessera/ui/chart/chart_companion_text.hpp"
#include "time_test_support.hpp"

#include <cmath>
#include <string>
#include <vector>

namespace {

using namespace tessera::test::chart_text;
using tessera::time::Instant;
using tessera::time::TimeZone;
using tessera::time_test::utc;

void time_labels() {
    const TimeZone zone;
    const Instant t = utc(2026, 9, 5, 14, 30, 5, 123456);
    const auto label = [&](chart::ChartTimeUnit unit) {
        return chart::chart_time_label(t, zone, unit);
    };
    expect(label(chart::ChartTimeUnit::Year) == "2026", "year label");
    expect(label(chart::ChartTimeUnit::Decade) == "2026", "decade label");
    expect(label(chart::ChartTimeUnit::Quarter) == "Q3 2026", "quarter label");
    expect(label(chart::ChartTimeUnit::Month) == "Sep 2026", "month label");
    expect(label(chart::ChartTimeUnit::Week) == "Sep 5", "week label");
    expect(label(chart::ChartTimeUnit::Day) == "Sep 5", "day label");
    expect(label(chart::ChartTimeUnit::Hour) == "14:30", "hour label");
    expect(label(chart::ChartTimeUnit::Minute) == "14:30", "minute label");
    expect(label(chart::ChartTimeUnit::Second) == "14:30:05", "second label");
    expect(label(chart::ChartTimeUnit::Millisecond) == "14:30:05.123", "millisecond label");
    expect(label(chart::ChartTimeUnit::Microsecond) == "14:30:05.123456", "microsecond label");
    expect(chart::chart_time_label(utc(2026, 9, 5), zone, chart::ChartTimeUnit::Hour) == "Sep 5",
           "an hour tick at local midnight shows the date");
    expect(chart::chart_month_name(1) == "Jan" && chart::chart_month_name(12) == "Dec" &&
               chart::chart_month_name(0).empty() && chart::chart_month_name(13).empty(),
           "month names");
}

void zones_and_dates() {
    const auto plus_one = TimeZone::fixed_offset(3600);
    expect(plus_one.has_value(), "a fixed offset zone");
    expect(chart::chart_time_label(utc(2026, 9, 5, 23, 30), *plus_one, chart::ChartTimeUnit::Day) ==
               "Sep 6",
           "the label is read in the zone");
    expect(chart::chart_date_text(utc(2026, 9, 5, 14, 30), TimeZone{}) == "2026-09-05",
           "date text");
    expect(chart::chart_date_time_text(utc(2026, 9, 5, 14, 30), TimeZone{}) == "2026-09-05 14:30",
           "date and time text");
    expect(chart::chart_date_text(utc(2026, 9, 5, 23, 30), *plus_one) == "2026-09-06",
           "date text follows the zone");
}

void fitting() {
    BlockBackend backend;
    const std::string text = "abcdefghij"; // 6 px per code point at 10 px
    expect(chart::chart_text_fit(backend, text, 10.0f, 100.0f) == text, "a fitting text is kept");
    const std::string cut = chart::chart_text_fit(backend, text, 10.0f, 33.0f);
    expect(!cut.empty() && cut != text && backend.width(cut, 10.0f) <= 33.0f,
           "a long text is cut to the width");
    expect(cut.starts_with("abcd"), "the cut keeps the longest prefix that fits with the ellipsis");
    expect(chart::chart_text_fit(backend, text, 10.0f, 1.0f).empty(), "no room gives no text");
}

void hashing() {
    const std::vector<chart::ChartTextRun> a = {chart::chart_text_run(
        "x", 11.0f, 5.0f, 9.0f, chart::ChartTextAnchor::Start, {1, 2, 3, 255})};
    std::vector<chart::ChartTextRun> b = a;
    expect(chart::chart_text_runs_hash(a) == chart::chart_text_runs_hash(b),
           "equal runs, equal hash");
    b[0].x = 6.0f;
    expect(chart::chart_text_runs_hash(a) != chart::chart_text_runs_hash(b),
           "a moved run changes it");
    b = a;
    b[0].text = "y";
    expect(chart::chart_text_runs_hash(a) != chart::chart_text_runs_hash(b),
           "other text changes it");
    b = a;
    b[0].color.g = 9;
    expect(chart::chart_text_runs_hash(a) != chart::chart_text_runs_hash(b),
           "other colour changes it");
    expect(chart::chart_text_runs_hash({}) != chart::chart_text_runs_hash(a), "no runs differ");
}

void palette() {
    const chart::ChartTextPalette light = chart::companion_text_palette(false);
    const chart::ChartTextPalette dark = chart::companion_text_palette(true);
    expect(light.text.r < 100 && dark.text.r > 150, "dark text is light, light text is dark");
    expect(light.series.empty() && dark.series.empty(), "no series colours");
}

void tooltip() {
    BlockBackend backend;
    const chart::ChartTextContext ctx{&backend, 1.0f};
    const chart::ChartTextPalette pal = chart::companion_text_palette(false);
    const std::vector<std::string> lines = {"Title", "ab", "abcdefgh"};
    const tessera::rendering::rhi::Rect bounds{0, 0, 200, 100};
    const auto tip =
        chart::layout_companion_tooltip(lines, {50.0f, 50.0f}, bounds, ctx, pal, false);
    expect(tip.visible && tip.runs.size() == 3, "a tooltip with three lines");
    expect(near(tip.box.width, 8 * 6.6 + 12.0) && near(tip.box.height, 3 * 11.0 + 2 * 2.0 + 12.0),
           "the box is the text plus the padding");
    expect(near(tip.box.x, 62.0) && near(tip.box.y, 50.0 - 0.5 * tip.box.height),
           "to the right of the anchor, centred on it");
    expect(same_run(tip.runs[0],
                    chart::chart_text_run("Title", 11.0f, tip.box.x + 6.0f, tip.box.y + 6.0f + 8.8f,
                                          chart::ChartTextAnchor::Start, pal.text)),
           "the title is the first run in the text colour");
    expect(tip.runs[1].color.r == pal.muted.r && tip.runs[2].color.r == pal.muted.r, "muted rows");
    const auto flipped =
        chart::layout_companion_tooltip(lines, {180.0f, 50.0f}, bounds, ctx, pal, false);
    expect(near(flipped.box.x, 180.0 - 12.0 - flipped.box.width), "flips left near the right edge");
    const auto corner =
        chart::layout_companion_tooltip(lines, {5.0f, 2.0f}, bounds, ctx, pal, true);
    expect(near(corner.box.y, 0.0) && corner.box.x >= 0.0f, "clamped into the bounds");
    expect(corner.background.r < 100, "a dark tooltip has a dark panel");
    const chart::ChartTextContext big{&backend, 2.0f};
    const auto scaled =
        chart::layout_companion_tooltip(lines, {50.0f, 50.0f}, bounds, big, pal, false);
    expect(near(scaled.box.width, 8 * 13.2 + 24.0), "sizes follow the device scale");
    expect(!chart::layout_companion_tooltip({}, {0, 0}, bounds, ctx, pal, false).visible,
           "no lines, no tooltip");
    expect(!chart::layout_companion_tooltip(lines, {0, 0}, bounds, {}, pal, false).visible,
           "no backend, no tooltip");
}

} // namespace

int main() {
    time_labels();
    zones_and_dates();
    fitting();
    hashing();
    palette();
    tooltip();
    return g_failures == 0 ? 0 : 1;
}
