// SPDX-License-Identifier: MIT
//
// CSS animation of SVG presentation properties (issue #1322): the animatable set the registry now
// carries (`stroke`, `fill`, `opacity`, `transform`, `stroke-dashoffset`, `stroke-dasharray`, `d`),
// the typed `d` morph and its named rejection, the dash-list interpolator, and the paint-time
// override application. Fixed keyframe samples, no clock.

#include "tessera/foundation/value/path_data_parse.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/svg_paint_values.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/dash_array_interpolation.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/animation/path_data_interpolation.hpp"
#include "tessera/ui/paint/vector_draw.hpp"
#include "tessera/ui/paint/vector_paint_override.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/syntax/keyframes.hpp"

#include <cmath>
#include <string>
#include <vector>

namespace {

namespace animation = tessera::ui::animation;
namespace rendering = tessera::rendering;
namespace style = tessera::ui::style;
using tessera::ui::paint::apply_vector_paint_overrides;
using tessera::ui::paint::VectorDraw;

int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "svg_animation: " << message << "\n";
        ++g_failures;
    }
}

style::KeyframeBlock block(std::string property, std::string from, std::string to) {
    style::KeyframeBlock block;
    block.name = "svg";
    block.steps.push_back(style::KeyframeStep{
        0.0, {style::Declaration{std::move(property), std::move(from), false, 0}}});
    block.steps.push_back(
        style::KeyframeStep{100.0,
                            {style::Declaration{block.steps.front().declarations.front().property,
                                                std::move(to), false, 0}}});
    return block;
}

std::string sample(const style::KeyframeBlock& keyframes, double seconds) {
    animation::KeyframeTiming timing;
    timing.duration = 1.0;
    timing.fill = animation::FillMode::Both;
    const auto sampled = animation::sample_keyframes(keyframes, timing, seconds);
    return sampled.empty() ? std::string() : sampled.front().value;
}

void registry() {
    expect(style::property_id("d") != style::PropertyId::Count, "`d` has a property id");
    expect(style::property_id("stroke-dasharray") != style::PropertyId::Count,
           "`stroke-dasharray` has a property id");
    expect(style::property_id("stroke-dashoffset") != style::PropertyId::Count,
           "`stroke-dashoffset` has a property id");
    style::PropertyRegistry registry;
    expect(registry.supported("d"), "the registry supports `d`");
    expect(registry.supported("stroke-dasharray"), "the registry supports `stroke-dasharray`");
    expect(registry.supported("stroke-dashoffset"), "the registry supports `stroke-dashoffset`");
}

void path_data_grammar() {
    const auto absolute = style::path_data_from_text("M 0 0 L 10 0 C 12 2 14 4 16 0 Z");
    expect(absolute.ok() && absolute.value.commands.size() == 4,
           "absolute M/L/C/Z parse into four commands");
    expect(absolute.value.commands[0].kind == style::PathDataCommandKind::move_to &&
               absolute.value.commands[0].p0.x == 0.0f,
           "the moveto keeps its point");

    const auto relative = style::path_data_from_text("m 4 4 l 8 0 h 4 v 4 z");
    expect(relative.ok() && relative.value.commands.size() == 5,
           "relative and H/V commands expand to line_to");
    expect(relative.value.commands[1].p0.x == 12.0f && relative.value.commands[2].p0.y == 4.0f,
           "relative coordinates resolve against the current point");
    expect(relative.value.commands[3].p0.y == 8.0f, "V resolves against the current y");

    const auto implicit = style::path_data_from_text("M 0 0 10 0 20 0");
    expect(implicit.ok() && implicit.value.commands.size() == 3 &&
               implicit.value.commands[1].kind == style::PathDataCommandKind::line_to,
           "an implicit repeat after moveto is a lineto");

    const auto smooth = style::path_data_from_text("M 0 0 C 0 4 4 4 4 0 S 8 -4 8 0");
    expect(smooth.ok() && smooth.value.commands.size() == 3 &&
               smooth.value.commands[2].kind == style::PathDataCommandKind::cubic_to &&
               smooth.value.commands[2].p0.x == 4.0f && smooth.value.commands[2].p0.y == -4.0f,
           "S reflects the previous cubic control");

    const auto arc = style::path_data_from_text("M 0 0 A 5 5 0 0 1 10 0");
    expect(arc.unsupported && !arc.invalid, "an arc is reported as unsupported, not malformed");
    const auto broken = style::path_data_from_text("M 0");
    expect(broken.invalid, "missing coordinates are malformed");
}

void typed_morph() {
    const auto from = style::path_data_from_text("M 0 0 L 10 0 L 10 10 Z").value;
    const auto to = style::path_data_from_text("M 0 0 L 20 0 L 20 20 Z").value;
    const auto mixed = animation::interpolate_path_data_typed(from, to, 0.5);
    expect(mixed.has_value() && mixed->commands.size() == 4, "equal command lists morph");
    if (mixed.has_value()) {
        expect(mixed->commands[1].p0.x == 15.0f && mixed->commands[1].p0.y == 0.0f,
               "the first line endpoint blends");
        expect(mixed->commands[2].p0.x == 15.0f && mixed->commands[2].p0.y == 15.0f,
               "the second line endpoint blends");
        std::string text;
        animation::format_path_data_typed_into(text, *mixed);
        expect(text == "M 0 0L 15 0L 15 15Z", "the formatted morph is canonical path data");
    }

    const auto different = style::path_data_from_text("M 0 0 L 10 0 L 10 10 Z").value;
    const auto square = style::path_data_from_text("M 0 0 L 10 0 L 10 10 L 0 10 Z").value;
    const std::uint64_t before = animation::path_data_morph_rejections();
    expect(!animation::path_data_morph_compatible(different, square),
           "a different command list is not a morph");
    expect(!animation::interpolate_path_data_typed(different, square, 0.5).has_value(),
           "a mismatched pair is rejected");
    expect(animation::path_data_morph_rejections() == before + 1,
           "a rejected pair counts the named diagnostic");
}

void keyframe_sampling() {
    expect(sample(block("stroke-dashoffset", "0", "100"), 0.5) == "50",
           "stroke-dashoffset interpolates numerically");
    expect(sample(block("stroke-dasharray", "10 20", "30 40"), 0.5) == "20 30",
           "stroke-dasharray interpolates entry by entry");
    expect(sample(block("stroke-dasharray", "10", "10 20"), 0.5) == "10 15",
           "a shorter dash list repeats to the longer one");
    expect(sample(block("stroke-dasharray", "none", "10 20"), 0.5).empty() ||
               sample(block("stroke-dasharray", "none", "10 20"), 0.5) == "none" ||
               sample(block("stroke-dasharray", "none", "10 20"), 0.5).find("15") ==
                   std::string::npos,
           "`none` to a list does not interpolate a partial dash");

    const std::string morph = sample(block("d", "M 0 0 L 10 0 Z", "M 0 0 L 20 0 Z"), 0.5);
    expect(morph == "M 0 0L 15 0Z", "a `d` keyframe pair morphs");

    const std::uint64_t before = animation::path_data_morph_rejections();
    const std::string held = sample(block("d", "M 0 0 L 10 0 Z", "M 0 0 L 10 0 L 10 10 Z"), 0.9);
    expect(held == "M 0 0 L 10 0 Z",
           "a mismatched `d` pair holds the from value instead of flipping at 50 %");
    expect(animation::path_data_morph_rejections() > before,
           "the sampler reports the rejected morph");

    const std::string fill = sample(block("fill", "red", "blue"), 0.5);
    expect(!fill.empty() && fill != "red" && fill != "blue", "fill uses colour interpolation");

    const std::string opacity = sample(block("opacity", "0", "1"), 0.5);
    expect(opacity == "0.5", "opacity interpolates numerically");
}

void paint_overrides() {
    using rendering::path::FillRule;
    using rendering::path::PathShape;
    using rendering::path::SegmentKind;
    rendering::path::SvgDocument document;
    PathShape shape;
    shape.path.segments = {
        {SegmentKind::move_to, {0.0f, 0.0f}, {}, {}},
        {SegmentKind::line_to, {10.0f, 0.0f}, {}, {}},
    };
    shape.paint.fill = rendering::path::Rgba8{255, 0, 0, 255};
    shape.paint.stroke = rendering::path::StrokeStyle{rendering::path::Rgba8{0, 0, 0, 255}, 2.0f};
    document.shapes.push_back(shape);
    document.width = 10;
    document.height = 10;

    const std::vector<rendering::path::PathSegment> segments = {
        {SegmentKind::move_to, {0.0f, 0.0f}, {}, {}},
        {SegmentKind::line_to, {5.0f, 5.0f}, {}, {}},
        {SegmentKind::line_to, {10.0f, 0.0f}, {}, {}},
    };
    const std::vector<float> dash{4.0f, 2.0f};
    VectorDraw draw;
    draw.segments = segments;
    draw.dash = dash;
    draw.dash_offset = 3.0f;
    expect(draw.has_geometry_override(), "a geometry or dash draw is flagged");
    expect(tessera::ui::paint::has_vector_paint_overrides(draw),
           "the sink treats a geometry draw as override-bearing");

    const rendering::path::SvgDocument derived = apply_vector_paint_overrides(document, draw);
    expect(derived.shapes.size() == 1 && derived.shapes[0].path.segments.size() == 3,
           "CSS `d` replaces the decoded geometry");
    expect(derived.shapes[0].path.fill_rule == FillRule::non_zero, "the shape keeps its fill rule");
    expect(derived.shapes[0].paint.fill.has_value() && derived.shapes[0].paint.fill->r == 255,
           "the shape keeps the document paint");
    expect(derived.shapes[0].paint.stroke.has_value() &&
               derived.shapes[0].paint.stroke->dash.size() == 2 &&
               derived.shapes[0].paint.stroke->dash_offset == 3.0f,
           "the dash pattern and phase reach the stroke");
    expect(
        !apply_vector_paint_overrides(document, VectorDraw{}).shapes[0].paint.stroke->dash.size(),
        "a draw without dashing leaves the stroke solid");

    const style::SvgDashArray parsed = *style::stroke_dasharray_from_text("6, 3");
    expect(parsed.count == 2 && parsed.lengths[0] == 6.0f && parsed.lengths[1] == 3.0f,
           "the dash grammar accepts comma and space separators");
    expect(style::stroke_dashoffset_from_text("-4px").value_or(0.0f) == -4.0f,
           "a negative dash offset parses");
    expect(!style::stroke_dasharray_from_text("8 8 8 8 8 8 8 8 8 8 8 8 8 8 8 8 8").has_value(),
           "a dash list past the entry cap is rejected");
}

} // namespace

int main() {
    registry();
    path_data_grammar();
    typed_morph();
    keyframe_sampling();
    paint_overrides();
    if (g_failures != 0) {
        tessera::testing::err() << "svg_animation: " << g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "svg_animation: ok\n";
    return 0;
}
