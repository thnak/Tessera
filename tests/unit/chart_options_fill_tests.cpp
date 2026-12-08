// SPDX-License-Identifier: MIT
//
// Fill, stroke and pattern options of the options chart (docs/design/chart-apexcharts-parity.md
// section 2): validation diagnostics, and what build_options_chart_scene draws for them: rounded
// bars, gradient bands, hatch patterns, markers, dashed grid, stripes, line and area charts.

#include "chart_fill_support.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/options_chart.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <expected>
#include <string>

namespace {

using namespace tessera::ui::chart;
using namespace tessera::test::chart_fill;

constexpr std::uint32_t kW = 200;
constexpr std::uint32_t kH = 120;

class CountingRasterizer final : public rp::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "counting";
    }
    [[nodiscard]] std::expected<rp::RasterStats, rp::RasterError>
    rasterize(std::span<const rp::PathShape> shapes, const rp::RasterTarget&) override {
        ++calls;
        return rp::RasterStats{static_cast<std::uint32_t>(shapes.size())};
    }
    int calls = 0;
};

ChartSpec bar_spec(std::vector<std::vector<double>> series) {
    ChartSpec spec;
    spec.type = ChartType::Bar;
    for (std::size_t i = 0; i < series.size(); ++i) {
        spec.series.push_back({"S" + std::to_string(i + 1), std::move(series[i]), {}});
    }
    spec.options.xaxis.categories = {"A", "B", "C"};
    return spec;
}

ChartSpec line_spec(ChartType type, std::vector<double> values) {
    ChartSpec spec;
    spec.type = type;
    spec.series.push_back({"S", std::move(values), {}});
    return spec;
}

bool has_code(const std::vector<ChartDiagnostic>& d, const char* code) {
    return std::ranges::any_of(d, [&](const ChartDiagnostic& x) { return x.code == code; });
}

bool has_error(const std::vector<ChartDiagnostic>& d, const char* code) {
    return std::ranges::any_of(d, [&](const ChartDiagnostic& x) {
        return x.code == code && x.severity == ChartDiagnosticSeverity::Error;
    });
}

// The marks (shapes after the grid and axes) of a scene.
std::vector<rp::PathShape> marks_of(const OptionsChartScene& s) {
    return {s.shapes.begin() + static_cast<std::ptrdiff_t>(s.static_shapes), s.shapes.end()};
}

void validation() {
    ChartSpec spec = bar_spec({{1, 2, 3}});
    expect(validate_chart_options(spec).empty(), "the default fill, stroke and markers are valid");

    ChartSpec fill = spec;
    fill.options.fill.opacity = 1.5f;
    expect(has_error(validate_chart_options(fill), "TESSERA_CHART_FILL"), "fill.opacity above 1");
    fill = spec;
    fill.options.fill.gradient.opacity_to = -0.1f;
    expect(has_error(validate_chart_options(fill), "TESSERA_CHART_FILL"),
           "a gradient opacity below 0");
    fill = spec;
    fill.options.fill.pattern.spacing = 1.0f;
    expect(has_error(validate_chart_options(fill), "TESSERA_CHART_FILL"),
           "pattern spacing below 2");
    fill.options.fill.pattern.spacing = 100.0f;
    expect(has_error(validate_chart_options(fill), "TESSERA_CHART_FILL"),
           "pattern spacing above 64");
    fill = spec;
    fill.options.fill.pattern.line_width = 0.0f;
    expect(has_error(validate_chart_options(fill), "TESSERA_CHART_FILL"), "pattern line_width 0");
    fill = spec;
    fill.options.fill.pattern.element_size = std::nanf("");
    expect(has_error(validate_chart_options(fill), "TESSERA_CHART_FILL"),
           "pattern element_size NaN");

    ChartSpec stroke = spec;
    stroke.options.stroke.width = -1.0f;
    expect(has_error(validate_chart_options(stroke), "TESSERA_CHART_STROKE"),
           "negative stroke width");
    stroke = spec;
    stroke.options.stroke.dash_array = {4.0f, -1.0f};
    auto d = validate_chart_options(stroke);
    expect(has_error(d, "TESSERA_CHART_STROKE") && d[0].path == "options.stroke.dash_array[1]",
           "a negative dash entry names its index");
    stroke = spec;
    stroke.options.stroke.dash_array.assign(10, 2.0f);
    d = validate_chart_options(stroke);
    expect(!has_chart_errors(d) && has_code(d, "TESSERA_CHART_DASH_ARRAY"),
           "more than eight dash entries is a warning");
    stroke.options.stroke.dash_array = {0.0f, 0.0f};
    expect(has_code(validate_chart_options(stroke), "TESSERA_CHART_DASH_ARRAY"),
           "an all-zero dash array is a warning");
    stroke = spec;
    stroke.options.grid.stroke_dash_array = {3.0f, std::nanf("")};
    expect(has_error(validate_chart_options(stroke), "TESSERA_CHART_STROKE"),
           "a NaN grid dash entry is an error");

    ChartSpec marker = spec;
    marker.options.markers.size = 100.0f;
    expect(has_error(validate_chart_options(marker), "TESSERA_CHART_MARKER"),
           "marker size above 64");
    ChartSpec radius = spec;
    radius.options.bar.border_radius = 500.0f;
    expect(has_error(validate_chart_options(radius), "TESSERA_CHART_BAR_RADIUS"),
           "border_radius above 200");

    ChartSpec ignored = line_spec(ChartType::Line, {1, 2, 3});
    ignored.options.fill.type = ChartFillType::Pattern;
    d = validate_chart_options(ignored);
    expect(!has_chart_errors(d) && has_code(d, "TESSERA_CHART_FILL_IGNORED"),
           "a pattern fill on a line is a warning");
    ignored.type = ChartType::Area;
    ignored.options.fill.type = ChartFillType::Gradient;
    expect(!has_code(validate_chart_options(ignored), "TESSERA_CHART_FILL_IGNORED"),
           "a gradient on an area is drawn");
}

void rounded_bars() {
    using App = ChartBarRadiusApplication;
    ChartSpec spec = bar_spec({{10, -5, 20}});
    const auto plain = build_options_chart_scene(spec, kW, kH);
    expect(count_kind(marks_of(plain)[0].path, rp::SegmentKind::cubic_to) == 0 &&
               marks_of(plain)[0].path.segments.size() == 15,
           "no radius: three plain rectangles, the same outline as before");

    spec.options.bar.border_radius = 6.0f;
    auto scene = build_options_chart_scene(spec, kW, kH);
    expect(count_kind(marks_of(scene)[0].path, rp::SegmentKind::cubic_to) == 6,
           "end: two arcs per bar, rising or falling");
    spec.options.bar.border_radius_application = App::Around;
    scene = build_options_chart_scene(spec, kW, kH);
    expect(count_kind(marks_of(scene)[0].path, rp::SegmentKind::cubic_to) == 12,
           "around: four arcs per bar");

    spec = bar_spec({{10, 20, 5}, {5, 10, 15}});
    spec.options.bar.stacked = true;
    spec.options.bar.border_radius = 6.0f;
    scene = build_options_chart_scene(spec, kW, kH);
    auto marks = marks_of(scene);
    expect(marks.size() == 2 && count_kind(marks[0].path, rp::SegmentKind::cubic_to) == 0 &&
               count_kind(marks[1].path, rp::SegmentKind::cubic_to) == 6,
           "stacked, last: only the outermost segment of each stack is rounded");
    spec.options.bar.border_radius_stacked = ChartBarRadiusStacked::All;
    marks = marks_of(build_options_chart_scene(spec, kW, kH));
    expect(count_kind(marks[0].path, rp::SegmentKind::cubic_to) == 6 &&
               count_kind(marks[1].path, rp::SegmentKind::cubic_to) == 6,
           "stacked, all: every segment is rounded");

    spec = bar_spec({{10, -5, 20}});
    spec.options.bar.horizontal = true;
    spec.options.bar.border_radius = 4.0f;
    scene = build_options_chart_scene(spec, kW, kH);
    expect(scene.horizontal && count_kind(marks_of(scene)[0].path, rp::SegmentKind::cubic_to) == 6,
           "horizontal bars round their ends too");
    const Bounds b = bounds_of(marks_of(scene)[0].path);
    expect(b.x0 >= scene.plot.x - 1e-3f && b.x1 <= scene.plot.right() + 1e-3f,
           "the rounded bars stay inside the plot");
}

double shape_area_sum(const std::vector<rp::PathShape>& shapes) {
    double total = 0.0;
    for (const rp::PathShape& s : shapes) {
        total += path_area(s.path);
    }
    return total;
}

void gradient_bars() {
    ChartSpec spec = bar_spec({{10}});
    spec.options.fill.type = ChartFillType::Gradient;
    const auto scene = build_options_chart_scene(spec, kW, kH);
    const auto marks = marks_of(scene);
    const ChartBarRect& bar = scene.bars.at(0);
    expect(marks.size() > 4, "a gradient bar is stepped bands");
    expect(near(shape_area_sum(marks), static_cast<double>(bar.rect.width) * bar.rect.height, 1e-2),
           "the bands tile the bar exactly");
    bool falling = true;
    for (std::size_t i = 1; i < marks.size(); ++i) {
        falling = falling && marks[i].paint.fill->a <= marks[i - 1].paint.fill->a;
    }
    expect(falling && marks.front().paint.fill->a > 200 && marks.back().paint.fill->a < 60,
           "the opacity falls from 0.9 at the top to 0.15 at the bottom");

    spec.options.fill.gradient.opacity_from = 0.2f;
    spec.options.fill.gradient.opacity_to = 1.0f;
    spec.options.fill.gradient.to_color = rp::Rgba8{255, 0, 0, 255};
    const auto custom = marks_of(build_options_chart_scene(spec, kW, kH));
    expect(custom.front().paint.fill->a < 70 && custom.back().paint.fill->a > 230 &&
               custom.back().paint.fill->r > 200,
           "gradient opacity and the target colour are honoured");

    spec.options.bar.border_radius = 8.0f;
    const auto round = build_options_chart_scene(spec, kW, kH);
    const double full = static_cast<double>(bar.rect.width) * bar.rect.height;
    expect(shape_area_sum(marks_of(round)) < full - 5.0,
           "a rounded gradient bar is clipped by its outline");
}

void pattern_bars() {
    ChartSpec spec = bar_spec({{10, 20, 15}});
    spec.options.fill.type = ChartFillType::Pattern;
    spec.options.fill.pattern.kind = ChartPatternKind::SlantedLines;
    spec.options.fill.pattern.line_width = 2.0f;
    auto scene = build_options_chart_scene(spec, kW, kH);
    auto marks = marks_of(scene);
    expect(marks.size() == 2 * 3 && marks[0].paint.fill && !marks[0].paint.stroke &&
               marks[1].paint.stroke && marks[1].paint.stroke->width == 2.0f,
           "each bar is a faint base and one stroke shape of hatch lines");
    expect(marks[0].paint.fill->a == 46, "the base is the series colour at 0.18 opacity");
    const ChartBarRect& first = scene.bars.at(0);
    bool inside = true;
    for (const rp::PathSegment& s : marks[1].path.segments) {
        inside = inside && s.p0.x >= first.rect.x - 1e-3f && s.p0.x <= first.rect.right() + 1e-3f &&
                 s.p0.y >= first.rect.y - 1e-3f && s.p0.y <= first.rect.bottom() + 1e-3f;
    }
    expect(inside, "every hatch endpoint lies in its bar");

    spec.options.fill.pattern.kind = ChartPatternKind::Circles;
    marks = marks_of(build_options_chart_scene(spec, kW, kH));
    expect(marks.size() == 6 && marks[1].paint.fill && !marks[1].paint.stroke &&
               count_kind(marks[1].path, rp::SegmentKind::close) > 3,
           "circles are filled polygons");

    spec.options.bar.border_radius = 8.0f;
    spec.options.fill.pattern.kind = ChartPatternKind::VerticalLines;
    scene = build_options_chart_scene(spec, kW, kH);
    marks = marks_of(scene);
    expect(count_kind(marks[0].path, rp::SegmentKind::cubic_to) == 2 && marks[1].paint.stroke,
           "a rounded pattern bar has a rounded base and hatch");
}

void solid_opacity_and_stripes_and_dash() {
    ChartSpec spec = bar_spec({{10, 20, 15}});
    spec.options.fill.opacity = 0.5f;
    auto marks = marks_of(build_options_chart_scene(spec, kW, kH));
    expect(marks.size() == 1 && marks[0].paint.fill->a == 128, "fill.opacity scales a solid bar");

    spec = bar_spec({{10, 20, 15}});
    const auto solid_scene = build_options_chart_scene(spec, kW, kH);
    spec.options.grid.stroke_dash_array = {4.0f, 3.0f};
    const auto dashed = build_options_chart_scene(spec, kW, kH);
    expect(dashed.static_shapes == solid_scene.static_shapes, "a dashed grid adds no shape");
    // shapes[0] is the grid; solid rules are one rectangle each, dashed ones many short pieces.
    const rp::Path& solid_grid = solid_scene.shapes[0].path;
    const rp::Path& dashed_grid = dashed.shapes[0].path;
    expect(dashed_grid.segments.size() > solid_grid.segments.size() * 10,
           "a dashed grid line is many short rectangles");
    bool short_pieces = true;
    for (std::size_t i = 0; i + 4 < dashed_grid.segments.size(); i += 5) {
        short_pieces =
            short_pieces &&
            dashed_grid.segments[i + 1].p0.x - dashed_grid.segments[i].p0.x <= 4.0f + 1e-3f;
    }
    expect(short_pieces, "no dash is longer than the on length");

    spec.options.grid.stroke_dash_array.clear();
    spec.options.grid.row_stripes = true;
    const auto striped = build_options_chart_scene(spec, kW, kH);
    expect(striped.static_shapes == solid_scene.static_shapes + 1 &&
               striped.shapes[0].paint.fill->a * 2 >= solid_scene.shapes[0].paint.fill->a - 1 &&
               striped.shapes[0].paint.fill->a < solid_scene.shapes[0].paint.fill->a,
           "row stripes add one fainter shape under the grid");
    double stripe_h = 0.0;
    for (const rp::PathSegment& s : striped.shapes[0].path.segments) {
        if (s.kind == rp::SegmentKind::line_to && s.p0.x == striped.plot.right()) {
            stripe_h += 1.0;
        }
    }
    expect(stripe_h > 0.0, "the stripes span the plot width");
}

void markers() {
    ChartSpec spec;
    spec.type = ChartType::Scatter;
    spec.series = {{"A", {}, {{1, 2, 0}, {2, 4, 0}, {3, 3, 0}}}};
    auto circle = build_options_chart_scene(spec, kW, kH);
    expect(count_kind(marks_of(circle)[0].path, rp::SegmentKind::cubic_to) == 12,
           "scatter marks default to circles");
    spec.options.markers.shape = ChartMarkerShape::Diamond;
    auto diamond = build_options_chart_scene(spec, kW, kH);
    const std::vector<rp::PathShape> diamond_marks = marks_of(diamond);
    const rp::Path& p = diamond_marks[0].path;
    expect(count_kind(p, rp::SegmentKind::cubic_to) == 0 && p.segments.size() == 15 &&
               diamond.marks.size() == 3,
           "a diamond marker is three four-sided subpaths");
    spec.options.markers.shape = ChartMarkerShape::Triangle;
    expect(marks_of(build_options_chart_scene(spec, kW, kH))[0].path.segments.size() == 12,
           "a triangle marker is a move, two lines and a close");
    spec.options.fill.opacity = 0.25f;
    expect(marks_of(build_options_chart_scene(spec, kW, kH))[0].paint.fill->a == 64,
           "fill.opacity applies to scatter marks");
}

void line_and_area() {
    ChartSpec spec = line_spec(ChartType::Line, {3, 7, 4, 9, 5});
    spec.options.xaxis.categories = {"a", "b", "c", "d", "e"};
    spec.options.stroke.width = 3.0f;
    auto scene = build_options_chart_scene(spec, kW, kH);
    expect(scene.line_points.size() == 1 && scene.line_points[0].size() == 5,
           "one point per category");
    const float step = scene.plot.width / 5.0f;
    expect(near(scene.line_points[0][0].x, scene.plot.x + step * 0.5f, 1e-3) &&
               near(scene.line_points[0][4].x, scene.plot.x + step * 4.5f, 1e-3),
           "points sit at category centres");
    auto marks = marks_of(scene);
    expect(marks.size() == 1 && marks[0].paint.stroke && marks[0].paint.stroke->width == 3.0f &&
               !marks[0].paint.fill && marks[0].path.segments.size() == 5 &&
               count_kind(marks[0].path, rp::SegmentKind::line_to) == 4,
           "a straight line is one stroke shape");

    spec.options.stroke.curve = ChartCurve::Smooth;
    marks = marks_of(build_options_chart_scene(spec, kW, kH));
    expect(count_kind(marks[0].path, rp::SegmentKind::cubic_to) == 4,
           "a smooth line has cubic arcs");
    spec.options.stroke.curve = ChartCurve::Stepline;
    marks = marks_of(build_options_chart_scene(spec, kW, kH));
    expect(count_kind(marks[0].path, rp::SegmentKind::line_to) == 8,
           "a stepline has two lines per step");

    spec.options.stroke.curve = ChartCurve::Straight;
    spec.options.stroke.dash_array = {8.0f, 4.0f};
    marks = marks_of(build_options_chart_scene(spec, kW, kH));
    expect(marks.size() == 1 && count_kind(marks[0].path, rp::SegmentKind::move_to) > 5,
           "a dashed line is many on pieces");

    spec.options.stroke.dash_array.clear();
    spec.options.markers.size = 4.0f;
    spec.options.markers.shape = ChartMarkerShape::Square;
    marks = marks_of(build_options_chart_scene(spec, kW, kH));
    expect(marks.size() == 2 && marks[1].paint.fill &&
               count_kind(marks[1].path, rp::SegmentKind::move_to) == 5,
           "markers follow the line, one glyph per point");

    spec.options.markers.size = 0.0f;
    spec.series[0].data = {1, std::nan(""), 3, 4, 2};
    scene = build_options_chart_scene(spec, kW, kH);
    expect(std::isnan(scene.line_points[0][1].y) &&
               count_kind(marks_of(scene)[0].path, rp::SegmentKind::move_to) == 1,
           "a gap splits the line; the lone point before it draws nothing");

    ChartSpec area = line_spec(ChartType::Area, {3, 7, 4, 9, 5});
    scene = build_options_chart_scene(area, kW, kH);
    marks = marks_of(scene);
    expect(marks.size() == 2 && marks[0].paint.fill && marks[0].paint.fill->a == 89 &&
               marks[1].paint.stroke,
           "an area is a fill at 0.35 opacity under its line");
    area.options.fill.type = ChartFillType::Gradient;
    marks = marks_of(build_options_chart_scene(area, kW, kH));
    expect(marks.size() > 5 && marks.back().paint.stroke &&
               marks[0].paint.fill->a > marks[marks.size() - 2].paint.fill->a,
           "a gradient area is stepped bands, fading towards the baseline, under its line");
    area.options.stroke.width = 0.0f;
    marks = marks_of(build_options_chart_scene(area, kW, kH));
    expect(!marks.back().paint.stroke, "stroke width 0 draws no line");
}

bool same_shape(const rp::PathShape& a, const rp::PathShape& b) {
    if (a.path.segments.size() != b.path.segments.size() ||
        a.paint.fill.has_value() != b.paint.fill.has_value() ||
        a.paint.stroke.has_value() != b.paint.stroke.has_value()) {
        return false;
    }
    if (a.paint.fill &&
        (a.paint.fill->r != b.paint.fill->r || a.paint.fill->a != b.paint.fill->a)) {
        return false;
    }
    for (std::size_t i = 0; i < a.path.segments.size(); ++i) {
        const auto& x = a.path.segments[i];
        const auto& y = b.path.segments[i];
        if (x.kind != y.kind || x.p0.x != y.p0.x || x.p0.y != y.p0.y || x.p2.x != y.p2.x) {
            return false;
        }
    }
    return true;
}

void animated_frames_match_final() {
    for (const ChartFillType type :
         {ChartFillType::Solid, ChartFillType::Gradient, ChartFillType::Pattern}) {
        ChartSpec spec = bar_spec({{10, 20, 15}, {5, 10, 15}});
        spec.options.bar.stacked = true;
        spec.options.bar.border_radius = 5.0f;
        spec.options.fill.type = type;
        const auto scene = build_options_chart_scene(spec, kW, kH);
        const auto records = options_chart_records(scene);
        const auto shapes = options_chart_animated_shapes(spec, scene, records);
        bool same = shapes.size() == scene.shapes.size();
        for (std::size_t i = 0; same && i < shapes.size(); ++i) {
            same = same_shape(shapes[i], scene.shapes[i]);
        }
        expect(same, "the final tween records draw the same shapes as the static scene, styled "
                     "bars included");
    }
}

void raster() {
    CountingRasterizer rec;
    OptionsChartConfig config;
    config.width = kW;
    config.height = kH;
    config.spec = line_spec(ChartType::Area, {1, 4, 2, 6});
    config.spec.options.stroke.curve = ChartCurve::Monotone;
    OptionsChartRaster raster(rec, config);
    const auto first = raster.update();
    expect(first.changed && !first.failed && rec.calls == 1 &&
               raster.scene().line_points.size() == 1,
           "a line chart draws through the raster");
    expect(!raster.animating(), "a line chart has no tween running");
    ChartSpec bad = config.spec;
    bad.options.fill.opacity = 7.0f;
    std::vector<ChartDiagnostic> diagnostics;
    expect(!raster.set_spec(bad, &diagnostics) && has_error(diagnostics, "TESSERA_CHART_FILL") &&
               raster.spec().options.fill.opacity == std::nullopt,
           "an invalid fill is refused and the old spec stays");
}

} // namespace

int main() {
    validation();
    rounded_bars();
    gradient_bars();
    pattern_bars();
    solid_opacity_and_stripes_and_dash();
    markers();
    line_and_area();
    animated_frames_match_final();
    raster();
    if (g_failures == 0) {
        std::puts("chart_options_fill_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}
