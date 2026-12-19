// SPDX-License-Identifier: MIT
//
// ADR-085 slice 5: aggregate properties (background/mask layers, shadows, filters and the
// transform family) are parsed once at prepare into the shared aggregate table and read as
// `ValueTag::Ref` by consumers; holes keep the text fallback. Deterministic: no clock, fonts,
// network or GPU.

#include "../../src/ui/paint/paint_gradient.hpp"
#include "../../src/ui/paint/paint_properties.hpp"
#include "../../src/ui/paint/paint_shadow.hpp"
#include "../../src/ui/paint/paint_text_shadow.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/filter_value.hpp"
#include "tessera/foundation/value/layer_geometry.hpp"
#include "tessera/foundation/value/mask_layers.hpp"
#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/stylesheet_blob.hpp"
#include "tessera/ui/style/transform/transform.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

namespace {

using namespace tessera::ui::style;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "typed_aggregates: " << message << "\n";
    }
    return condition;
}

bool near(float a, float b) {
    return std::abs(a - b) <= 1e-4f;
}

constexpr std::string_view kSheet = R"css(
.agg {
  color: #112233;
  background-image: linear-gradient(90deg, #ff0000 0%, #0000ff 100%);
  mask-image: linear-gradient(black, transparent);
  box-shadow: 1px 2px 3px 4px rgba(0, 0, 0, 0.5), inset 0 0 2px currentColor;
  text-shadow: 1px 1px 2px #000000;
  filter: blur(2px) brightness(1.5);
  backdrop-filter: blur(4px) saturate(2);
  transform: translate(10%, 20px) rotate(45deg) scale(2, 3) skew(10deg) matrix(1, 0, 0, 1, 5, 6);
  transform-origin: right bottom;
  translate: 5px 10%;
  rotate: 30deg;
  scale: 2 150%;
  clip-path: inset(10% 20px round 4px);
  mask-mode: luminance, alpha;
  mask-origin: content-box, padding-box;
  mask-clip: border-box, no-clip;
  mask-composite: exclude;
  object-fit: cover;
  object-position: right 10px bottom 5px;
}
.hole {
  background-image: var(--bg);
  transform: translate(var(--x), 2px);
  box-shadow: var(--s);
  filter: var(--f);
}
.none {
  background-image: none;
  box-shadow: none;
  filter: none;
  transform: none;
}
)css";

ComputedStyle compute_for(const CompiledStyleSheet& sheet, const char* class_name) {
    StyleNode node;
    node.set_tag("div");
    node.set_class_text(class_name);
    return sheet.compute(node, nullptr);
}

bool parse_and_table_shapes() {
    TypedTables tables;
    const auto transform = parse_typed_value(PropertyId::Transform, "rotate(45deg)", tables);
    const auto same = parse_typed_value(PropertyId::Transform, "rotate(45deg)", tables);
    const auto other = parse_typed_value(PropertyId::Transform, "scale(2)", tables);
    const auto shadow = parse_typed_value(PropertyId::BoxShadow, "1px 2px red", tables);
    const auto filter = parse_typed_value(PropertyId::Filter, "blur(2px)", tables);
    const auto backdrop = parse_typed_value(PropertyId::BackdropFilter, "blur(3px)", tables);
    const auto background =
        parse_typed_value(PropertyId::BackgroundImage, "linear-gradient(red, blue)", tables);
    const auto clip = parse_typed_value(PropertyId::ClipPath, "inset(10% 20px)", tables);
    const auto mask_mode = parse_typed_value(PropertyId::MaskMode, "luminance, alpha", tables);
    const auto object_position =
        parse_typed_value(PropertyId::ObjectPosition, "right 10px bottom 5px", tables);
    const auto none = parse_typed_value(PropertyId::Transform, "none", tables);
    const auto hole = parse_typed_value(PropertyId::Transform, "translate(var(--x), 2px)", tables);
    bool ok = expect(transform && transform->tag == ValueTag::Ref &&
                         tables.aggregates.at(transform->payload).kind == AggregateKind::Transform,
                     "transform parses to a Ref into the aggregate table");
    ok = expect(same && transform && same->payload == transform->payload,
                "equal aggregate text deduplicates to one table entry") &&
         ok;
    ok = expect(other && transform && other->payload != transform->payload,
                "different aggregate text appends a table entry") &&
         ok;
    ok = expect(shadow && shadow->tag == ValueTag::Ref &&
                    tables.aggregates.at(shadow->payload).kind == AggregateKind::BoxShadows,
                "box-shadow parses to a Ref") &&
         ok;
    ok = expect(filter && filter->tag == ValueTag::Ref &&
                    tables.aggregates.at(filter->payload).kind == AggregateKind::Filter,
                "filter parses to a Ref") &&
         ok;
    ok = expect(backdrop && backdrop->tag == ValueTag::Ref &&
                    tables.aggregates.at(backdrop->payload).kind == AggregateKind::BackdropFilter,
                "backdrop-filter parses to a Ref") &&
         ok;
    ok = expect(background && background->tag == ValueTag::Ref &&
                    tables.aggregates.at(background->payload).kind ==
                        AggregateKind::BackgroundLayers,
                "background-image parses to a Ref") &&
         ok;
    ok = expect(clip && clip->tag == ValueTag::Ref &&
                    tables.aggregates.at(clip->payload).kind == AggregateKind::ClipPath,
                "clip-path parses to a Ref") &&
         ok;
    ok = expect(mask_mode && mask_mode->tag == ValueTag::Ref &&
                    tables.aggregates.at(mask_mode->payload).kind == AggregateKind::MaskMode,
                "mask-mode parses to a Ref") &&
         ok;
    ok = expect(object_position && object_position->tag == ValueTag::Ref &&
                    tables.aggregates.at(object_position->payload).kind ==
                        AggregateKind::ObjectPosition,
                "object-position parses to a Ref") &&
         ok;
    ok = expect(none && none->tag == ValueTag::Keyword &&
                    tables.keywords.text(none->payload) == "none",
                "none stays a keyword") &&
         ok;
    ok = expect(!hole, "var() stays a hole") && ok;
    ok = expect(value_to_text(*transform, tables) == "rotate(45deg)",
                "a Ref prints back its canonical text") &&
         ok;
    return ok;
}

bool prepare_types_aggregates_and_counts_once() {
    bool ok = true;
    if (!kParseCountersEnabled) {
        return true;
    }
    reset_parse_counts();
    const PreparedStyleSheet prepared = prepare_stylesheet(
        ".a { transform: translate(10px, 20px); filter: blur(2px); "
        "background-image: linear-gradient(90deg, red, blue); box-shadow: 1px 2px red; }\n");
    ok = expect(prepared.items.size() == 1 && prepared.items[0].declarations.size() == 4,
                "prepare keeps the four aggregate declarations") &&
         ok;
    ok = expect(parse_count(ParseKind::Length) >= 2 && parse_count(ParseKind::Number) >= 1,
                "prepare parses aggregate numbers/lengths once") &&
         ok;
    ok = expect(prepared.typed_tables->aggregates.size() >= 4,
                "the prepared aggregate table holds every declaration") &&
         ok;
    for (const Declaration& declaration : prepared.items[0].declarations) {
        ok = expect(declaration.typed.tag == ValueTag::Ref,
                    "each aggregate declaration is typed at prepare") &&
             ok;
    }
    // Computing from the prepared sheet parses no style value.
    const CompiledStyleSheet sheet(prepared);
    reset_parse_counts();
    StyleNode node;
    node.set_tag("div");
    node.set_class_text("a");
    (void)sheet.compute(node, nullptr);
    ok = expect(parse_count(ParseKind::Length) == 0 && parse_count(ParseKind::Number) == 0 &&
                    parse_count(ParseKind::Color) == 0,
                "computing typed aggregate declarations parses nothing") &&
         ok;
    return ok;
}

bool blob_round_trip_and_old_version_rejected() {
    const PreparedStyleSheet prepared = prepare_stylesheet(kSheet);
    const std::vector<std::uint8_t> bytes = serialize_stylesheet(prepared);
    const auto loaded = load_stylesheet_blob(bytes);
    bool ok = expect(loaded.has_value(), "a v4 aggregate blob loads");
    if (loaded) {
        ok = expect(prepared.typed_tables->aggregates.size() >= 8 &&
                        prepared.typed_tables->aggregates.equals(loaded->typed_tables->aggregates),
                    "the aggregate table round-trips exactly") &&
             ok;
        ok = expect(loaded->items.size() == prepared.items.size(),
                    "prepared items round-trip with aggregates") &&
             ok;
        for (std::size_t i = 0; i < prepared.items.size() && i < loaded->items.size(); ++i) {
            for (std::size_t d = 0; d < prepared.items[i].declarations.size() &&
                                    d < loaded->items[i].declarations.size();
                 ++d) {
                ok = expect(prepared.items[i].declarations[d].typed ==
                                loaded->items[i].declarations[d].typed,
                            "a declaration's aggregate Ref round-trips") &&
                     ok;
            }
        }
    }
    std::vector<std::uint8_t> old = bytes;
    old[4] = 3;
    const auto rejected = load_stylesheet_blob(old);
    ok = expect(!rejected && rejected.error().code == BlobErrorCode::UnsupportedFormatVersion,
                "a v3 blob is rejected") &&
         ok;
    return ok;
}

bool cascade_append_and_intern() {
    const CompiledStyleSheet first(parse_stylesheet(
        ".a { transform: rotate(10deg); filter: blur(2px); background-image: none; }"));
    const CompiledStyleSheet second(
        parse_stylesheet(".b { box-shadow: 0 0 1px red; transform: scale(2); }"));
    CompiledStyleSheet combined(parse_stylesheet(".a { color: red; }"));
    combined.append_sheet(first);
    combined.append_sheet(second);
    const ComputedStyle a = compute_for(combined, "a");
    const ComputedStyle b = compute_for(combined, "b");
    const ComputedStyle a_again = compute_for(combined, "a");
    bool ok =
        expect(a.aggregate(PropertyId::Transform) != nullptr &&
                   std::get_if<TransformValue>(a.aggregate(PropertyId::Transform)) != nullptr &&
                   a.aggregate(PropertyId::Filter) != nullptr &&
                   std::get_if<Filter>(a.aggregate(PropertyId::Filter)) != nullptr,
               "appended sheet aggregates resolve through the remapped table");
    ok = expect(b.aggregate(PropertyId::BoxShadow) != nullptr &&
                    b.aggregate(PropertyId::Transform) != nullptr &&
                    std::get_if<TransformValue>(b.aggregate(PropertyId::Transform)) != nullptr,
                "a second appended sheet remaps its aggregate refs") &&
         ok;
    ok = expect(a.find_typed(PropertyId::Transform) && a_again.find_typed(PropertyId::Transform) &&
                    *a.find_typed(PropertyId::Transform) ==
                        *a_again.find_typed(PropertyId::Transform),
                "equal computes carry the same aggregate ref") &&
         ok;
    const ComputedStyle none = compute_for(combined, "none");
    ok = expect(none.aggregate(PropertyId::Transform) == nullptr &&
                    none.typed_keyword(PropertyId::Transform) == "none",
                "none is a typed keyword, not an aggregate") &&
         ok;
    return ok;
}

bool consumers_read_typed_aggregates_without_parsing() {
    const CompiledStyleSheet sheet(parse_stylesheet(kSheet));
    const ComputedStyle style = compute_for(sheet, "agg");
    const ComputedStyle hole = compute_for(sheet, "hole");
    bool ok = expect(style.find_typed(PropertyId::Transform) &&
                         style.find_typed(PropertyId::Transform)->tag == ValueTag::Ref &&
                         style.find_typed(PropertyId::BoxShadow) &&
                         style.find_typed(PropertyId::BoxShadow)->tag == ValueTag::Ref &&
                         style.find_typed(PropertyId::Filter) &&
                         style.find_typed(PropertyId::Filter)->tag == ValueTag::Ref &&
                         style.find_typed(PropertyId::BackgroundImage) &&
                         style.find_typed(PropertyId::BackgroundImage)->tag == ValueTag::Ref,
                     "computed style carries aggregate Refs");
    const auto* transform = style.aggregate(PropertyId::Transform);
    const auto* origin = style.aggregate(PropertyId::TransformOrigin);
    const auto* translate = style.aggregate(PropertyId::Translate);
    const auto* rotate = style.aggregate(PropertyId::Rotate);
    const auto* scale = style.aggregate(PropertyId::Scale);
    ok = expect(transform && origin && translate && rotate && scale &&
                    std::get_if<TransformValue>(transform) &&
                    std::get_if<TransformOriginValue>(origin) &&
                    std::get_if<TranslateValue>(translate) && std::get_if<RotateValue>(rotate) &&
                    std::get_if<ScaleValue>(scale),
                "the transform family reads typed aggregate specs") &&
         ok;
    if (kParseCountersEnabled) {
        reset_parse_counts();
        const tessera::rendering::rhi::Color current =
            tessera::ui::paint::detail::current_color(style);
        tessera::ui::Node node(1);
        std::optional<BackgroundLayerList> background_storage;
        std::optional<BackgroundLayerList> mask_storage;
        const auto* background = tessera::ui::paint::detail::resolve_layers(
            node, style, tessera::rendering::rhi::Rect{0.0f, 0.0f, 100.0f, 100.0f}, nullptr,
            background_storage);
        const auto* mask = tessera::ui::paint::detail::mask_layers(style, nullptr, mask_storage);
        const auto box = tessera::ui::paint::detail::box_shadows(style, current);
        const auto text = tessera::ui::paint::detail::text_shadows(style, current);
        const auto filter = tessera::ui::paint::detail::filter_value(style);
        const auto backdrop = tessera::ui::paint::detail::backdrop_filter_value(style);
        const auto outsets = tessera::ui::paint::detail::shadow_outsets(style);
        const auto text_outsets = tessera::ui::paint::detail::text_shadow_outsets(style);
        const auto clip = tessera::ui::paint::detail::clip_path_shape(
            style, tessera::rendering::rhi::Rect{0.0f, 0.0f, 100.0f, 100.0f});
        const tessera::rendering::rhi::Mat3 matrix = compute_transform(
            std::get_if<TransformValue>(transform), std::get_if<TransformOriginValue>(origin),
            std::get_if<TranslateValue>(translate), std::get_if<RotateValue>(rotate),
            std::get_if<ScaleValue>(scale), 200.0f, 100.0f);
        ok = expect(background != nullptr && background->count >= 1 && mask != nullptr &&
                        mask->count >= 1,
                    "typed background/mask layers reach the paint consumers") &&
             ok;
        ok = expect(box.count == 2 && box.items[1].inset && box.items[1].color.a > 0.0f &&
                        text.count == 1 && text.items[0].blur == 2.0f && filter.has_value() &&
                        backdrop.has_value() && outsets.blurred && text_outsets.blurred &&
                        clip.has_value() && clip->kind == tessera::ui::NodeClip::Kind::RoundedRect,
                    "typed shadows/filters/clip-path resolve to the same paint values") &&
             ok;
        const auto* mask_mode_aggregate = style.aggregate(PropertyId::MaskMode);
        const auto* object_position = style.aggregate(PropertyId::ObjectPosition);
        ok = expect(mask_mode_aggregate != nullptr &&
                        std::get_if<LayerValueList<MaskMode>>(mask_mode_aggregate) != nullptr &&
                        object_position != nullptr &&
                        std::get_if<LayerPositionList>(object_position) != nullptr,
                    "typed mask and object-position aggregates read from the style") &&
             ok;
        ok = expect(parse_count(ParseKind::Length) == 0 && parse_count(ParseKind::Number) == 0 &&
                        parse_count(ParseKind::Color) == 0,
                    "aggregate consumers parse nothing on the steady path") &&
             ok;
        const auto reference = compute_transform(
            "translate(10%, 20px) rotate(45deg) scale(2, 3) skew(10deg) matrix(1, 0, 0, 1, 5, 6)",
            "right bottom", IndividualTransforms{"5px 10%", "30deg", "2 150%"}, 200.0f, 100.0f);
        bool same = reference.has_value();
        for (int i = 0; same && i < 9; ++i) {
            same = near(matrix.m[i], reference->m[i]);
        }
        ok = expect(same, "typed transform evaluation matches the text path") && ok;
    }
    // Holes keep the text fallback and no typed aggregate.
    ok = expect(!hole.aggregate(PropertyId::Transform) &&
                    !hole.aggregate(PropertyId::BackgroundImage) &&
                    !hole.aggregate(PropertyId::BoxShadow) && !hole.aggregate(PropertyId::Filter) &&
                    hole.find(PropertyId::Transform) != nullptr &&
                    hole.find(PropertyId::BackgroundImage) != nullptr,
                "var() aggregate values stay raw with text fallback") &&
         ok;
    // A hand-built style parses parseable aggregates into the self-contained inline tables (ADR-085
    // slice 7b/7f), with no sheet handle needed.
    ComputedStyle manual;
    manual.set("transform", "rotate(45deg)");
    manual.set("filter", "blur(2px)");
    const AggregateValue* inline_transform = manual.aggregate(PropertyId::Transform);
    ok = expect(inline_transform != nullptr &&
                    std::holds_alternative<TransformValue>(*inline_transform) &&
                    tessera::ui::paint::detail::filter_value(manual).has_value(),
                "a hand-built style types its aggregates inline") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = parse_and_table_shapes();
    ok = prepare_types_aggregates_and_counts_once() && ok;
    ok = blob_round_trip_and_old_version_rejected() && ok;
    ok = cascade_append_and_intern() && ok;
    ok = consumers_read_typed_aggregates_without_parsing() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "typed_aggregates: ok\n";
    return 0;
}
