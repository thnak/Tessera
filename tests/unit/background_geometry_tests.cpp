// SPDX-License-Identifier: MIT
//
// Background layer geometry (issue #1883 slice 5): the shared size/position/repeat parsers, the
// three registered longhands (initial values, validation, aggregate storage, @supports), the
// `background` shorthand's position / size / repeat expansion, and the footprint rule that a node
// setting no geometry longhand stores no geometry entry.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"
#include "tessera/ui/style/computed_value.hpp"
#include "tessera/ui/style/layer_geometry.hpp"
#include "tessera/ui/style/property_registry.hpp"
#include "tessera/ui/style/supports.hpp"

#include <cmath>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using namespace tessera::ui::style;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "background_geometry: " << message << "\n";
    }
    return condition;
}

bool near(float a, float b) {
    return std::abs(a - b) < 1e-4f;
}

const Declaration* find(const PropertyExpansionResult& result, std::string_view property) {
    for (const Declaration& declaration : result.declarations) {
        if (declaration.property == property) {
            return &declaration;
        }
    }
    return nullptr;
}

bool sizes() {
    const auto auto_size = parse_layer_size("auto");
    const auto cover = parse_layer_size(" COVER ");
    const auto contain = parse_layer_size("contain");
    const auto one = parse_layer_size("30px");
    const auto two = parse_layer_size("50% 12px");
    const auto half_auto = parse_layer_size("20px auto");
    const auto auto_half = parse_layer_size("auto 25%");
    bool ok =
        expect(auto_size && auto_size->width.kind == LayerLength::Kind::Auto &&
                   auto_size->height.kind == LayerLength::Kind::Auto,
               "auto is auto/auto") &&
        expect(cover && cover->cover && !cover->contain &&
                   cover->width.kind == LayerLength::Kind::Auto,
               "cover is case-insensitive") &&
        expect(contain && contain->contain && !contain->cover, "contain") &&
        expect(one && one->width.kind == LayerLength::Kind::Px &&
                   near(one->width.value, 30.0f) &&
                   one->height.kind == LayerLength::Kind::Auto,
               "one length leaves the height auto") &&
        expect(two && two->width.kind == LayerLength::Kind::Percent &&
                   near(two->width.value, 0.5f) && two->height.kind == LayerLength::Kind::Px &&
                   near(two->height.value, 12.0f),
               "a percentage is a fraction, a second length is the height") &&
        expect(half_auto && half_auto->width.kind == LayerLength::Kind::Px &&
                   half_auto->height.kind == LayerLength::Kind::Auto,
               "20px auto") &&
        expect(auto_half && auto_half->width.kind == LayerLength::Kind::Auto &&
                   auto_half->height.kind == LayerLength::Kind::Percent,
               "auto 25%");
    for (const char* bad :
         {"", "-5px", "cover contain", "1px 2px 3px", "2em", "10", "auto auto auto"}) {
        ok = expect(!parse_layer_size(bad), "a size outside the grammar is rejected") && ok;
    }
    return ok;
}

bool positions() {
    const auto center = parse_layer_position("center");
    const auto left = parse_layer_position("left");
    const auto top = parse_layer_position("top");
    const auto corner = parse_layer_position("right bottom");
    const auto swapped = parse_layer_position("bottom right");
    const auto lengths = parse_layer_position("10px 25%");
    const auto mixed = parse_layer_position("left 7px");
    const auto edges = parse_layer_position("right 10px bottom 20%");
    const auto edges_swapped = parse_layer_position("bottom 20% right 10px");
    const auto three = parse_layer_position("left 5px bottom");
    bool ok =
        expect(center && near(center->x.fraction, 0.5f) && near(center->y.fraction, 0.5f),
               "one keyword centres the other axis") &&
        expect(left && near(left->x.fraction, 0.0f) && near(left->y.fraction, 0.5f),
               "left centres the vertical axis") &&
        expect(top && near(top->x.fraction, 0.5f) && near(top->y.fraction, 0.0f),
               "top centres the horizontal axis") &&
        expect(corner && near(corner->x.fraction, 1.0f) && near(corner->y.fraction, 1.0f),
               "right bottom") &&
        expect(swapped && near(swapped->x.fraction, 1.0f) && near(swapped->y.fraction, 1.0f),
               "a keyword pair may come in either order") &&
        expect(lengths && near(lengths->x.px, 10.0f) && near(lengths->y.fraction, 0.25f),
               "px is an offset, a percentage a fraction of the free space") &&
        expect(mixed && near(mixed->x.fraction, 0.0f) && near(mixed->y.px, 7.0f), "left 7px") &&
        expect(edges && near(edges->x.fraction, 1.0f) && near(edges->x.px, -10.0f) &&
                   near(edges->y.fraction, 0.8f),
               "an offset from the right/bottom edge counts inwards") &&
        expect(edges_swapped && near(edges_swapped->x.fraction, 1.0f) &&
                   near(edges_swapped->x.px, -10.0f) && near(edges_swapped->y.fraction, 0.8f),
               "edge pairs may come in either order") &&
        expect(three && near(three->x.px, 5.0f) && near(three->y.fraction, 1.0f),
               "three values name one edge offset and one bare edge");
    for (const char* bad : {"", "left right", "top bottom", "10px left", "top 10px 20px", "1em",
                            "left top bottom", "a b c d e"}) {
        ok = expect(!parse_layer_position(bad),
                    "a position outside the grammar is rejected") &&
             ok;
    }
    return ok;
}

bool repeats() {
    const auto x = parse_layer_repeat("repeat-x");
    const auto y = parse_layer_repeat("repeat-y");
    const auto pair = parse_layer_repeat("space round");
    const auto one = parse_layer_repeat("no-repeat");
    const auto both = parse_layer_repeat("repeat");
    bool ok = expect(x && x->x == LayerRepeatKind::Repeat && x->y == LayerRepeatKind::NoRepeat,
                     "repeat-x is repeat no-repeat") &&
              expect(y && y->x == LayerRepeatKind::NoRepeat && y->y == LayerRepeatKind::Repeat,
                     "repeat-y is no-repeat repeat") &&
              expect(pair && pair->x == LayerRepeatKind::Space && pair->y == LayerRepeatKind::Round,
                     "two keywords are x then y") &&
              expect(one && one->x == LayerRepeatKind::NoRepeat &&
                         one->y == LayerRepeatKind::NoRepeat,
                     "one keyword is both axes") &&
              expect(both && both->x == LayerRepeatKind::Repeat && both->y == LayerRepeatKind::Repeat,
                     "repeat is both axes");
    for (const char* bad : {"", "repeat-x repeat", "stretch", "repeat repeat repeat"}) {
        ok = expect(!parse_layer_repeat(bad), "a repeat outside the grammar is rejected") && ok;
    }
    return ok;
}

bool lists_and_initial_values() {
    const auto sizes = parse_layer_size_list("10px, 20px 30px, cover");
    const auto positions = parse_layer_position_list("left top, right 10px bottom");
    const auto repeats = parse_layer_repeat_list("repeat-x, space round");
    bool ok = expect(sizes && sizes->count == 3 &&
                         sizes->at_layer(1).width.kind == LayerLength::Kind::Px &&
                         near(sizes->at_layer(1).width.value, 20.0f),
                     "a size list keeps one value per layer") &&
              expect(sizes && near(sizes->at_layer(3).width.value, 10.0f) &&
                         sizes->at_layer(5).cover,
                     "a short size list repeats cyclically") &&
              expect(positions && positions->count == 2 &&
                         near(positions->at_layer(2).x.fraction, 0.0f) &&
                         near(positions->at_layer(3).x.fraction, 1.0f),
                     "a position list repeats cyclically") &&
              expect(repeats && repeats->count == 2 &&
                         repeats->at_layer(2).x == LayerRepeatKind::Repeat &&
                         repeats->at_layer(2).y == LayerRepeatKind::NoRepeat &&
                         repeats->at_layer(3).x == LayerRepeatKind::Space,
                     "a repeat list repeats cyclically");
    const LayerSizeList empty_sizes;
    const LayerPositionList empty_positions;
    const LayerRepeatList empty_repeats;
    ok = expect(is_initial_layer_size(empty_sizes.at_layer(7)) &&
                    is_initial_layer_position(empty_positions.at_layer(7)) &&
                    is_initial_layer_repeat(empty_repeats.at_layer(7)),
                "an absent list is the initial value on every layer") &&
         ok;
    ok = expect(is_initial_layer_size(*parse_layer_size("auto auto")) &&
                    is_initial_layer_position(*parse_layer_position("0% 0%")) &&
                    is_initial_layer_position(*parse_layer_position("left top")) &&
                    is_initial_layer_repeat(*parse_layer_repeat("repeat")),
                "the initial forms are recognised") &&
         ok;
    ok = expect(!is_initial_layer_size(*parse_layer_size("cover")) &&
                    !is_initial_layer_position(*parse_layer_position("bottom")) &&
                    !is_initial_layer_repeat(*parse_layer_repeat("no-repeat")),
                "non-initial values are recognised") &&
         ok;
    ok = expect(!parse_layer_size_list("10px,") && !parse_layer_size_list("") &&
                    !parse_layer_size_list("10px, nope") &&
                    !parse_layer_position_list("left, , right") &&
                    !parse_layer_repeat_list(
                        "repeat, repeat, repeat, repeat, repeat, repeat, repeat, repeat, repeat"),
                "an empty entry, a bad entry or more than 8 entries rejects the list") &&
         ok;
    return ok;
}

bool supports_matches() {
    const PropertyRegistry registry;
    const auto matches = [&](std::string_view text) {
        const auto parsed = parse_supports_condition(text);
        return parsed.ok && evaluate_supports(parsed.condition, registry);
    };
    return expect(matches("(background-size: 100% 66px)") &&
                      matches("(background-size: cover)") &&
                      matches("(background-position: right 10px bottom)") &&
                      matches("(background-repeat: no-repeat)"),
                  "valid geometry is supported") &&
           expect(!matches("(background-size: -2px)") &&
                      !matches("(background-position: left right)") &&
                      !matches("(background-repeat: stretch)"),
                  "invalid geometry is not supported");
}

bool registry_longhands_and_aggregates() {
    const PropertyRegistry registry;
    const PropertyInfo* size = registry.find("background-size");
    const PropertyInfo* position = registry.find("background-position");
    const PropertyInfo* repeat = registry.find("background-repeat");
    bool ok = expect(size != nullptr && size->initial == "auto" && !size->inherited &&
                         position != nullptr && position->initial == "0% 0%" &&
                         !position->inherited && repeat != nullptr &&
                         repeat->initial == "repeat" && !repeat->inherited,
                     "the three longhands are registered with their initial values") &&
              expect(registry.longhands("background") != nullptr &&
                         registry.longhands("background")->size() == 5,
                     "background expands to five longhands");
    const auto size_good = registry.expand(Declaration{"background-size", "10px, cover", false, 0});
    const auto pos_good =
        registry.expand(Declaration{"background-position", "left top, right 10px bottom", false, 0});
    const auto repeat_good =
        registry.expand(Declaration{"background-repeat", "repeat-x, space round", false, 0});
    ok = expect(size_good.declarations.size() == 1 && size_good.diagnostics.empty() &&
                    pos_good.declarations.size() == 1 && pos_good.diagnostics.empty() &&
                    repeat_good.declarations.size() == 1 && repeat_good.diagnostics.empty(),
                "valid lists are kept") &&
         ok;
    for (const auto& [name, bad] : std::vector<std::pair<const char*, const char*>>{
             {"background-size", "wat"},
             {"background-position", "left right"},
             {"background-repeat", "stretch"}}) {
        const auto rejected = registry.expand(Declaration{name, bad, false, 0});
        ok = expect(rejected.declarations.empty() && rejected.diagnostics.size() == 1,
                    "an invalid list drops the declaration with one diagnostic") &&
             ok;
    }
    const auto substituted =
        registry.expand(Declaration{"background-size", "var(--size)", false, 0});
    ok = expect(substituted.declarations.size() == 1, "a var() list is judged after substitution") &&
         ok;

    TypedTables tables;
    for (const auto& [property, text, kind] :
         std::vector<std::tuple<PropertyId, const char*, AggregateKind>>{
             {PropertyId::BackgroundSize, "100% 66px", AggregateKind::BackgroundSize},
             {PropertyId::BackgroundPosition, "right 10px bottom", AggregateKind::BackgroundPosition},
             {PropertyId::BackgroundRepeat, "no-repeat, repeat", AggregateKind::BackgroundRepeat}}) {
        const auto typed = parse_typed_value(property, text, tables);
        ok = expect(typed && typed->tag == ValueTag::Ref &&
                        tables.aggregates.at(typed->payload).kind == kind,
                    "geometry lists parse into the shared aggregate table") &&
             ok;
    }

    const CompiledStyleSheet sheet = compile_stylesheet(
        ".x { background-image: linear-gradient(red, blue); background-size: 100% 66px; "
        "background-position: bottom; background-repeat: no-repeat; }");
    StyleNode node;
    node.set_tag("view");
    node.set_class_text("x");
    const ComputedStyle style = sheet.compute(node, nullptr);
    const auto* parsed_size =
        std::get_if<LayerSizeList>(style.aggregate(PropertyId::BackgroundSize));
    const auto* parsed_position =
        std::get_if<LayerPositionList>(style.aggregate(PropertyId::BackgroundPosition));
    const auto* parsed_repeat =
        std::get_if<LayerRepeatList>(style.aggregate(PropertyId::BackgroundRepeat));
    ok = expect(parsed_size && parsed_size->count == 1 &&
                    parsed_size->at_layer(0).width.kind == LayerLength::Kind::Percent &&
                    near(parsed_size->at_layer(0).width.value, 1.0f) &&
                    parsed_size->at_layer(0).height.kind == LayerLength::Kind::Px &&
                    near(parsed_size->at_layer(0).height.value, 66.0f),
                "computed background-size resolves to its typed aggregate") &&
         ok;
    ok = expect(parsed_position && parsed_position->count == 1 &&
                    near(parsed_position->at_layer(0).x.fraction, 0.5f) &&
                    near(parsed_position->at_layer(0).y.fraction, 1.0f),
                "computed background-position resolves to its typed aggregate") &&
         ok;
    ok = expect(parsed_repeat && parsed_repeat->count == 1 &&
                    parsed_repeat->at_layer(0).x == LayerRepeatKind::NoRepeat,
                "computed background-repeat resolves to its typed aggregate") &&
         ok;
    return ok;
}

bool shorthand() {
    const PropertyRegistry registry;
    const auto expand = [&](const char* value) {
        return registry.expand(Declaration{"background", value, false, 0});
    };
    const auto full = expand(
        "linear-gradient(red, blue) center / cover no-repeat #102030");
    bool ok = expect(full.diagnostics.empty() && full.declarations.size() == 5,
                     "the shorthand expands to five longhands") &&
              expect(find(full, "background-image") &&
                         find(full, "background-image")->value == "linear-gradient(red, blue)",
                     "the image reaches background-image") &&
              expect(find(full, "background-position") &&
                         find(full, "background-position")->value == "center",
                     "the position reaches background-position") &&
              expect(find(full, "background-size") &&
                         find(full, "background-size")->value == "cover",
                     "the size reaches background-size") &&
              expect(find(full, "background-repeat") &&
                         find(full, "background-repeat")->value == "no-repeat",
                     "the repeat reaches background-repeat") &&
              expect(find(full, "background-color") &&
                         find(full, "background-color")->value == "#102030",
                     "the colour reaches background-color");

    // The components may come in any order; the shorthand keeps position then size.
    const auto mixed = expand(
        "no-repeat #102030 linear-gradient(red, blue) bottom / 100% 66px");
    ok = expect(mixed.diagnostics.empty() && find(mixed, "background-position") &&
                    find(mixed, "background-position")->value == "bottom" &&
                    find(mixed, "background-size") &&
                    find(mixed, "background-size")->value == "100% 66px" &&
                    find(mixed, "background-repeat") &&
                    find(mixed, "background-repeat")->value == "no-repeat",
                "mixed component order and the position / size pair") &&
         ok;

    const auto layers = expand(
        "linear-gradient(red, blue) center / 10px 20px repeat-x, #00ff00 bottom / cover no-repeat");
    ok = expect(layers.diagnostics.empty() && find(layers, "background-image") &&
                    find(layers, "background-image")->value == "linear-gradient(red, blue), none" &&
                    find(layers, "background-position") &&
                    find(layers, "background-position")->value == "center, bottom" &&
                    find(layers, "background-size") &&
                    find(layers, "background-size")->value == "10px 20px, cover" &&
                    find(layers, "background-repeat") &&
                    find(layers, "background-repeat")->value == "repeat-x, no-repeat" &&
                    find(layers, "background-color") &&
                    find(layers, "background-color")->value == "#00ff00",
                "per-layer geometry lists follow the layer order") &&
         ok;

    const auto reset = expand("none");
    ok = expect(reset.diagnostics.empty() && find(reset, "background-image") &&
                    find(reset, "background-image")->value == "none" &&
                    find(reset, "background-position") &&
                    find(reset, "background-position")->value == "0% 0%" &&
                    find(reset, "background-size") &&
                    find(reset, "background-size")->value == "auto" &&
                    find(reset, "background-repeat") &&
                    find(reset, "background-repeat")->value == "repeat" &&
                    find(reset, "background-color") &&
                    find(reset, "background-color")->value == "transparent",
                "none resets every longhand to its initial value") &&
         ok;

    const auto deferred = expand("var(--bg)");
    ok = expect(deferred.diagnostics.empty() && deferred.declarations.size() == 5,
                "a var() shorthand defers to all five longhands") &&
         ok;

    for (const char* bad :
         {"", "linear-gradient(red, blue) border-box", "padding-box", "content-box", "fixed",
          "local", "scroll", "linear-gradient(red, blue) center /", "linear-gradient(red, blue) / "
          "cover", "linear-gradient(red, blue) left right", "linear-gradient(red, blue) 1px 2px 3px",
          "linear-gradient(red, blue) stretch", "linear-gradient(red, blue) repeat-x repeat",
          "linear-gradient(red, blue) url(a.png)", "url(a.png) red", "#112233, #445566",
          "linear-gradient(red, blue) linear-gradient(red, blue)",
          "none, none, none, none, none, none, none, none, none"}) {
        const auto rejected = expand(bad);
        ok = expect(rejected.declarations.empty() && rejected.diagnostics.size() == 1,
                    "an unsupported background rejects the whole declaration with one diagnostic") &&
             ok;
    }
    return ok;
}

bool footprint() {
    const CompiledStyleSheet sheet = compile_stylesheet(
        ".plain { background-image: linear-gradient(red, blue); } "
        ".sized { background-image: linear-gradient(red, blue); background-size: 100% 66px; "
        "background-position: bottom; background-repeat: no-repeat; }");
    StyleNode plain_node;
    plain_node.set_tag("view");
    plain_node.set_class_text("plain");
    const ComputedStyle plain = sheet.compute(plain_node, nullptr);
    StyleNode sized_node;
    sized_node.set_tag("view");
    sized_node.set_class_text("sized");
    const ComputedStyle sized = sheet.compute(sized_node, nullptr);
    return expect(plain.delta().size() == 1, "only the background-image entry is stored") &&
           expect(plain.typed_delta().size() == 1, "one typed entry for background-image") &&
           expect(!plain.contains("background-size") && !plain.contains("background-position") &&
                      !plain.contains("background-repeat"),
                  "no geometry longhand is stored on a node that sets none") &&
           expect(*plain.find("background-size") == "auto" &&
                      *plain.find("background-position") == "0% 0%" &&
                      *plain.find("background-repeat") == "repeat",
                  "the initial geometry reads through the shared defaults") &&
           expect(sized.delta().size() == 4,
                  "the sized node stores its image plus the three geometry entries") &&
           expect(sized.contains("background-size") && sized.contains("background-position") &&
                      sized.contains("background-repeat"),
                  "the sized node holds the geometry entries itself");
}

} // namespace

int main() {
    bool ok = sizes();
    ok = positions() && ok;
    ok = repeats() && ok;
    ok = lists_and_initial_values() && ok;
    ok = supports_matches() && ok;
    ok = registry_longhands_and_aggregates() && ok;
    ok = shorthand() && ok;
    ok = footprint() && ok;
    if (!ok) {
        tessera::testing::err() << "background_geometry: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "background_geometry: ok\n";
    return 0;
}
