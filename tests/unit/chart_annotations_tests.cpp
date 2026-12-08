// SPDX-License-Identifier: MIT
// Annotations of the options chart (parity doc section 6): y and x lines, range bands, points,
// text and images on the scale they annotate, for vertical and horizontal bars, line and scatter;
// label placement with a deterministic block font, the image compositor, the text alternative,
// validation, and the wiring through the raster (bands under the marks, rules over them, present in
// every animation frame). Pixels: tests/gpu/chart_states_golden_tests.cpp.

#include "chart_anim_support.hpp"
#include "chart_text_support.hpp"
#include "tessera/ui/chart/chart_annotation_layout.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace tessera::test::chart_anim;
using tessera::test::chart_text::BlockBackend;
namespace rhi = tessera::rendering::rhi;

constexpr std::uint32_t kW = 240;
constexpr std::uint32_t kH = 140;

chart::ChartSpec bar_spec() {
    chart::ChartSpec spec;
    spec.type = chart::ChartType::Bar;
    spec.series = {{"A", {10, 20, 15, 5}, {}}};
    spec.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    return spec;
}

struct Box {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
};

Box box_of(const path::PathShape& s) {
    Box b;
    const auto add = [&](path::PointF p) {
        b.x0 = std::min(b.x0, p.x);
        b.y0 = std::min(b.y0, p.y);
        b.x1 = std::max(b.x1, p.x);
        b.y1 = std::max(b.y1, p.y);
    };
    for (const path::PathSegment& g : s.path.segments) {
        switch (g.kind) {
        case path::SegmentKind::move_to:
        case path::SegmentKind::line_to:
            add(g.p0);
            break;
        case path::SegmentKind::quad_to:
            add(g.p0);
            add(g.p1);
            break;
        case path::SegmentKind::cubic_to:
            add(g.p0);
            add(g.p1);
            add(g.p2);
            break;
        case path::SegmentKind::close:
            break;
        }
    }
    return b;
}

float value_y(const chart::OptionsChartScene& s, double v) {
    return s.plot.bottom() -
           static_cast<float>((v - s.value_min) / (s.value_max - s.value_min)) * s.plot.height;
}

chart::OptionsChartScene scene_of(const chart::ChartSpec& spec,
                                  const chart::ChartTextContext* text = nullptr) {
    return chart::build_options_chart_scene(spec, kW, kH, text);
}

chart::ChartLineAnnotation line_at(double at) {
    chart::ChartLineAnnotation l;
    l.at = at;
    return l;
}

void lines() {
    chart::ChartSpec spec = bar_spec();
    const chart::OptionsChartScene plain = scene_of(spec);
    spec.options.annotations.y_lines = {line_at(15.0), line_at(1000.0)};
    const chart::OptionsChartScene s = scene_of(spec);
    expect(s.annotations.over.size() == 1, "a line outside the axis range is not drawn");
    const Box b = box_of(s.annotations.over[0]);
    expect(near(b.x0, s.plot.x, 0.01) && near(b.x1, s.plot.right(), 0.01),
           "a y line spans the plot");
    expect(std::fabs((b.y0 + b.y1) * 0.5f - value_y(s, 15.0)) <= 1.0f, "at its value");
    expect(s.shapes.size() == plain.shapes.size() && s.static_shapes == plain.static_shapes,
           "rules are over the marks: the static shapes do not change");

    spec.options.annotations.y_lines[0].width = 0.0f;
    expect(scene_of(spec).annotations.over.empty(), "a zero width draws nothing");
    spec.options.annotations.y_lines = {line_at(15.0)};
    spec.options.annotations.y_lines[0].dash_array = {6.0f, 4.0f};
    const chart::OptionsChartScene dashed = scene_of(spec);
    const auto pieces = std::ranges::count_if(
        dashed.annotations.over[0].path.segments,
        [](const path::PathSegment& g) { return g.kind == path::SegmentKind::move_to; });
    expect(pieces >= 10, "a dashed rule is cut into its dashes");

    spec = bar_spec();
    chart::ChartLineAnnotation byname = line_at(0.0);
    byname.category = "Q3";
    chart::ChartLineAnnotation unknown = line_at(0.0);
    unknown.category = "Q9";
    spec.options.annotations.x_lines = {byname, unknown, line_at(0.5)};
    const chart::OptionsChartScene x = scene_of(spec);
    expect(x.annotations.over.size() == 2, "an unknown category is skipped");
    const Box q3 = box_of(x.annotations.over[0]);
    const float band = x.plot.width / 4.0f;
    expect(std::fabs((q3.x0 + q3.x1) * 0.5f - (x.plot.x + 2.5f * band)) <= 1.0f &&
               near(q3.y0, x.plot.y, 0.01) && near(q3.y1, x.plot.bottom(), 0.01),
           "an x line by category name sits on the band centre");
    const Box between = box_of(x.annotations.over[1]);
    expect(std::fabs((between.x0 + between.x1) * 0.5f - (x.plot.x + 1.0f * band)) <= 1.0f,
           "x 0.5 is between the first and second category");
}

void bands() {
    chart::ChartSpec spec = bar_spec();
    const chart::OptionsChartScene plain = scene_of(spec);
    chart::ChartBandAnnotation y;
    y.from = 10.0;
    y.to = 5.0; // order does not matter
    spec.options.annotations.y_bands = {y};
    chart::ChartBandAnnotation clipped;
    clipped.from = -100.0;
    clipped.to = 2.0;
    spec.options.annotations.y_bands.push_back(clipped);
    chart::ChartBandAnnotation outside;
    outside.from = 500.0;
    outside.to = 600.0;
    spec.options.annotations.y_bands.push_back(outside);
    chart::ChartBandAnnotation x;
    x.from = 0.5;
    x.to = 2.5;
    spec.options.annotations.x_bands = {x};
    const chart::OptionsChartScene s = scene_of(spec);
    expect(s.shapes.size() == plain.shapes.size() + 3 &&
               s.static_shapes == plain.static_shapes + 3 && s.annotations.over.empty(),
           "three bands are inserted under the marks and counted as static; the outside one is "
           "dropped");
    // The bands come after the grid and axes and before the marks.
    const Box first = box_of(s.shapes[plain.static_shapes]);
    expect(near(first.x0, s.plot.x, 0.01) && near(first.x1, s.plot.right(), 0.01) &&
               near(first.y0, value_y(s, 10.0), 0.01) && near(first.y1, value_y(s, 5.0), 0.01),
           "a y band spans the plot between its values");
    const Box second = box_of(s.shapes[plain.static_shapes + 1]);
    expect(near(second.y1, s.plot.bottom(), 0.01) && near(second.y0, value_y(s, 2.0), 0.01),
           "a band is clipped to the axis range");
    expect(s.shapes[plain.static_shapes].paint.fill->a == 36, "default band opacity 0.14");
    const Box xb = box_of(s.shapes[plain.static_shapes + 2]);
    const float band = s.plot.width / 4.0f;
    expect(near(xb.x0, s.plot.x + 1.0f * band, 0.01) && near(xb.x1, s.plot.x + 3.0f * band, 0.01) &&
               near(xb.y0, s.plot.y, 0.01) && near(xb.y1, s.plot.bottom(), 0.01),
           "an x band spans the plot between its positions");
}

void other_orientations() {
    chart::ChartSpec spec = bar_spec();
    spec.options.bar.horizontal = true;
    spec.options.annotations.y_lines = {line_at(15.0)};
    chart::ChartLineAnnotation by;
    by.category = "Q2";
    spec.options.annotations.x_lines = {by};
    const chart::OptionsChartScene s = scene_of(spec);
    expect(s.annotations.over.size() == 2, "a horizontal bar chart annotates too");
    const Box value = box_of(s.annotations.over[0]);
    const float vx =
        s.plot.x +
        static_cast<float>((15.0 - s.value_min) / (s.value_max - s.value_min)) * s.plot.width;
    expect(std::fabs((value.x0 + value.x1) * 0.5f - vx) <= 1.0f && near(value.y0, s.plot.y, 0.01),
           "a y line is a vertical rule at the value on the bottom axis");
    const Box cat = box_of(s.annotations.over[1]);
    expect(std::fabs((cat.y0 + cat.y1) * 0.5f - (s.plot.y + 1.5f * s.plot.height / 4.0f)) <= 1.0f &&
               near(cat.x1, s.plot.right(), 0.01),
           "an x line is a horizontal rule at the category band");

    chart::ChartSpec scatter;
    scatter.type = chart::ChartType::Scatter;
    scatter.series = {{"S", {}, {{0, 0}, {10, 10}}}};
    scatter.options.xaxis.min = 0.0;
    scatter.options.xaxis.max = 10.0;
    scatter.options.yaxis.min = 0.0;
    scatter.options.yaxis.max = 10.0;
    chart::ChartPointAnnotation p;
    p.x = 5.0;
    p.y = 5.0;
    p.size = 4.0f;
    scatter.options.annotations.points = {p};
    const chart::OptionsChartScene sc = scene_of(scatter);
    expect(sc.annotations.over.size() == 2, "a point has a ring and a glyph");
    const Box glyph = box_of(sc.annotations.over[1]);
    expect(near((glyph.x0 + glyph.x1) * 0.5, sc.plot.x + sc.plot.width * 0.5, 0.01) &&
               near((glyph.y0 + glyph.y1) * 0.5, sc.plot.y + sc.plot.height * 0.5, 0.01),
           "a scatter point annotation is at its x and y");
    expect(near(glyph.x1 - glyph.x0, 8.0, 0.01), "of its size");
    scatter.options.annotations.points[0].x = 50.0;
    expect(scene_of(scatter).annotations.over.empty(), "outside the numeric axis: not drawn");

    chart::ChartSpec line = bar_spec();
    line.type = chart::ChartType::Line;
    line.options.annotations.y_lines = {line_at(10.0)};
    expect(scene_of(line).annotations.over.size() == 1, "a line chart takes a y line");
}

void labels_and_text() {
    const BlockBackend backend;
    chart::ChartTextContext ctx;
    ctx.backend = &backend;
    ctx.scale = 2.0f;
    chart::ChartSpec spec = bar_spec();
    chart::ChartLineAnnotation target = line_at(10.0);
    target.label.text = "Target";
    target.label.font_size = 10.0f;
    spec.options.annotations.y_lines = {target};
    chart::ChartTextAnnotation note;
    note.text = "Note";
    note.x = 50.0f;
    note.y = 20.0f;
    note.align = chart::ChartAnnotationAlign::Center;
    note.font_size = 12.0f;
    spec.options.annotations.texts = {note};
    chart::ChartPointAnnotation point;
    point.x = 3.0;
    point.category = "Q4";
    point.y = 5.0;
    point.label.text = "Low";
    spec.options.annotations.points = {point};
    chart::ChartBandAnnotation band;
    band.from = 0.0;
    band.to = 10.0;
    band.label.text = "Safe";
    band.label.background = false;
    spec.options.annotations.y_bands = {band};

    // A tall raster, so the doubled font leaves room above the line.
    const chart::OptionsChartScene s = chart::build_options_chart_scene(spec, kW, 320, &ctx);
    const chart::ChartTextRun* label =
        tessera::test::chart_text::find_run(s.annotations.runs, "Target");
    expect(label != nullptr && near(label->px, 20.0, 0.01), "the label is at the scaled font size");
    expect(label != nullptr &&
               label->x + backend.width("Target", label->px) <= s.plot.right() + 0.01 &&
               label->x + backend.width("Target", label->px) >= s.plot.right() - 12.0f,
           "an End-aligned label sits at the right end of the plot");
    expect(label != nullptr && label->y < value_y(s, 10.0), "above its line");
    const auto plates = std::ranges::count_if(s.annotations.over, [](const path::PathShape& p) {
        return p.paint.fill && p.paint.fill->a == 246; // the theme surface plate
    });
    expect(plates >= 2, "labels with a background have a plate (the target and the point)");
    const chart::ChartTextRun* free_text =
        tessera::test::chart_text::find_run(s.annotations.runs, "Note");
    expect(
        free_text != nullptr && near(free_text->x, 100.0, 0.01) && near(free_text->y, 40.0, 0.01) &&
            free_text->anchor == chart::ChartTextAnchor::Middle && near(free_text->px, 24.0, 0.01),
        "free text is placed in logical pixels, scaled by the device scale");
    const chart::ChartTextRun* low = tessera::test::chart_text::find_run(s.annotations.runs, "Low");
    expect(low != nullptr && low->x >= s.plot.x &&
               low->x + backend.width("Low", low->px) <= s.plot.right() + 0.01,
           "a point label near the right edge flips inside the plot");
    expect(tessera::test::chart_text::find_run(s.annotations.runs, "Safe") != nullptr,
           "a band label is drawn");

    const chart::OptionsChartScene no_text = scene_of(spec);
    expect(no_text.annotations.runs.empty() && !no_text.annotations.over.empty(),
           "without a text backend the geometry stays and the words are omitted");
    const chart::OptionsChartScene again = chart::build_options_chart_scene(spec, kW, 320, &ctx);
    expect(tessera::test::chart_text::same_runs(s.annotations.runs, again.annotations.runs),
           "the layout is deterministic");
}

std::shared_ptr<chart::ChartAnnotationBitmap> bitmap(std::uint32_t w, std::uint32_t h,
                                                     std::vector<std::uint8_t> rgba) {
    auto b = std::make_shared<chart::ChartAnnotationBitmap>();
    b->width = w;
    b->height = h;
    b->rgba = std::move(rgba);
    return b;
}

void images() {
    std::vector<std::uint8_t> pixels(20 * 20 * 4, 0);
    const auto at = [&](int x, int y) { return pixels.data() + (y * 20 + x) * 4; };
    const auto red = bitmap(2, 2, {255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255});
    chart::ChartAnnotationImageDraw draw{{4.0f, 4.0f, 8.0f, 8.0f}, red};
    chart::draw_chart_annotation_images(pixels, 20, 20, std::span(&draw, 1));
    expect(at(6, 6)[0] == 255 && at(6, 6)[1] == 0 && at(6, 6)[3] == 255,
           "an opaque image is copied");
    expect(at(3, 6)[3] == 0 && at(12, 6)[3] == 0 && at(6, 12)[3] == 0, "and stays in its box");

    const auto half = bitmap(1, 1, {0, 0, 255, 128});
    draw = {{0.0f, 0.0f, 4.0f, 4.0f}, half};
    chart::draw_chart_annotation_images(pixels, 20, 20, std::span(&draw, 1));
    expect(at(1, 1)[2] == 255 && at(1, 1)[3] == 128,
           "a translucent image over nothing keeps its alpha");
    draw = {{4.0f, 4.0f, 2.0f, 2.0f}, half};
    chart::draw_chart_annotation_images(pixels, 20, 20, std::span(&draw, 1));
    expect(at(4, 4)[3] == 255 && at(4, 4)[2] > 100 && at(4, 4)[2] < 160 && at(4, 4)[0] > 100 &&
               at(4, 4)[0] < 160,
           "over an opaque red it blends: half blue, half red");

    std::vector<std::uint8_t> strip(8 * 1 * 4, 0);
    const auto two = bitmap(2, 1, {255, 0, 0, 255, 0, 0, 255, 255});
    chart::ChartAnnotationImageDraw wide{{0.0f, 0.0f, 8.0f, 1.0f}, two};
    chart::draw_chart_annotation_images(strip, 8, 1, std::span(&wide, 1));
    expect(strip[0] == 255 && strip[3] == 255 && strip[7 * 4 + 2] == 255 && strip[3 * 4 + 0] > 0 &&
               strip[3 * 4 + 0] < 255 && strip[3 * 4 + 2] > 0,
           "scaling up samples bilinearly: red, a blend, then blue");
    std::vector<std::uint8_t> strip2(8 * 1 * 4, 0);
    chart::draw_chart_annotation_images(strip2, 8, 1, std::span(&wide, 1));
    expect(strip == strip2, "compositing is deterministic");

    std::vector<std::uint8_t> small(4 * 4, 0);
    chart::ChartAnnotationImageDraw off{{-100.0f, -100.0f, 8.0f, 8.0f}, red};
    chart::draw_chart_annotation_images(small, 2, 2, std::span(&off, 1));
    expect(std::ranges::all_of(small, [](std::uint8_t v) { return v == 0; }),
           "an image outside the raster draws nothing");
    chart::draw_chart_annotation_images(small, 5, 5,
                                        std::span(&off, 1)); // buffer too small: ignored

    chart::ChartSpec spec = bar_spec();
    chart::ChartImageAnnotation image;
    image.x = 10.0f;
    image.y = 10.0f;
    image.width = 8.0f;
    image.height = 8.0f;
    image.bitmap = red;
    image.alt = "Logo";
    spec.options.annotations.images = {image};
    RecordingRasterizer rec;
    chart::OptionsChartConfig config;
    config.width = kW;
    config.height = kH;
    config.spec = spec;
    chart::OptionsChartRaster raster(rec, config);
    (void)raster.update();
    const std::uint8_t* px = raster.pixels().data() + (14 * kW + 14) * 4;
    expect(px[0] == 255 && px[3] == 255, "the raster composites the image");
    expect(chart::describe_options_chart(spec).find("image (Logo)") != std::string::npos,
           "and the alt text is in the description");
}

void wiring_and_description() {
    chart::ChartSpec spec = bar_spec();
    spec.options.animations = linear_animations();
    chart::ChartBandAnnotation band;
    band.from = 0.0;
    band.to = 8.0;
    chart::ChartLineAnnotation target = line_at(15.0);
    target.label.text = "Target";
    spec.options.annotations.y_bands = {band};
    spec.options.annotations.y_lines = {target};
    chart::ChartTextAnnotation note;
    note.text = "Peak";
    spec.options.annotations.texts = {note};
    RecordingRasterizer rec;
    chart::OptionsChartConfig config;
    config.width = kW;
    config.height = kH;
    config.spec = spec;
    chart::OptionsChartRaster raster(rec, config);
    (void)raster.update();
    const std::size_t rules = raster.scene().annotations.over.size();
    expect(rules == 1, "the rule is in the scene");
    const auto position_of = [&](const path::PathShape& wanted) {
        for (std::size_t i = 0; i < rec.drawn.size(); ++i) {
            if (fingerprint({rec.drawn[i]}) == fingerprint({wanted})) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };
    const int band_at = position_of(raster.scene().shapes[raster.scene().static_shapes - 1]);
    const int rule_at = position_of(raster.scene().annotations.over[0]);
    expect(band_at >= 0 && rule_at > band_at, "the band is drawn before the rule");
    (void)raster.advance(300.0);
    rec.clear();
    (void)raster.update();
    expect(position_of(raster.scene().annotations.over[0]) >= 0 &&
               position_of(raster.scene().shapes[raster.scene().static_shapes - 1]) >= 0,
           "annotations stay in every frame of the initial animation");

    const std::string text = chart::describe_options_chart(spec);
    expect(text.find("Annotations: ") != std::string::npos &&
               text.find("line at 15 (Target)") != std::string::npos &&
               text.find("range 0 to 8") != std::string::npos &&
               text.find("note: Peak") != std::string::npos,
           "the text alternative lists the annotations");
    expect(chart::describe_chart_annotations(bar_spec()).empty(), "and nothing without them");
}

void validation() {
    chart::ChartSpec spec = bar_spec();
    spec.options.annotations.y_lines = {line_at(std::nan(""))};
    chart::ChartBandAnnotation band;
    band.opacity = 2.0f;
    spec.options.annotations.y_bands = {band};
    chart::ChartImageAnnotation image;
    image.width = 4.0f;
    image.height = 4.0f;
    image.bitmap = bitmap(2, 2, {1, 2, 3}); // wrong size
    spec.options.annotations.images = {image};
    chart::ChartTextAnnotation text;
    text.font_size = 1.0f;
    spec.options.annotations.texts = {text};
    int errors = 0;
    std::string paths;
    for (const chart::ChartDiagnostic& d : chart::validate_chart_options(spec)) {
        if (d.code == "TESSERA_CHART_ANNOTATION" &&
            d.severity == chart::ChartDiagnosticSeverity::Error) {
            ++errors;
            paths += d.path + " ";
        }
    }
    expect(errors == 4, "four bad annotations are four errors");
    expect(paths.find("y_lines[0].at") != std::string::npos &&
               paths.find("y_bands[0].opacity") != std::string::npos &&
               paths.find("images[0].bitmap") != std::string::npos &&
               paths.find("texts[0].font_size") != std::string::npos,
           "each names its path");
    chart::ChartSpec many = bar_spec();
    many.options.annotations.y_lines.assign(chart::kMaxChartAnnotationsPerKind + 1, line_at(5.0));
    bool warned = false;
    for (const chart::ChartDiagnostic& d : chart::validate_chart_options(many)) {
        warned = warned || (d.code == "TESSERA_CHART_ANNOTATION_COUNT" &&
                            d.severity == chart::ChartDiagnosticSeverity::Warning);
    }
    expect(warned && !chart::has_chart_errors(chart::validate_chart_options(many)),
           "too many annotations of a kind is a warning, and the extra ones are not drawn");
    expect(scene_of(many).annotations.over.size() == chart::kMaxChartAnnotationsPerKind,
           "only the first 64 are laid out");
}

} // namespace

int main() {
    lines();
    bands();
    other_orientations();
    labels_and_text();
    images();
    wiring_and_description();
    validation();
    return finish("chart_annotations");
}
