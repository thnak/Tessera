// SPDX-License-Identifier: MIT
//
// The grid remainder of issue #1305 at the style layer: `grid-auto-columns`/`grid-auto-rows`, named
// lines, `grid-template-areas`/`grid-area`, `fit-content()` and `dense`. The grammar is shared by
// the validator, `@supports` and the layout engine (docs/specs/grid-v1.md), so these checks are the
// contract a stylesheet can rely on.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/supports.hpp"
#include "tessera/ui/style/syntax/parser.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::ui::style::Declaration;
using tessera::ui::style::evaluate_supports;
using tessera::ui::style::GridTrackKind;
using tessera::ui::style::parse_grid_areas;
using tessera::ui::style::parse_grid_auto_flow;
using tessera::ui::style::parse_grid_auto_tracks;
using tessera::ui::style::parse_grid_line;
using tessera::ui::style::parse_grid_template;
using tessera::ui::style::parse_supports_condition;
using tessera::ui::style::PropertyRegistry;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "grid_extras_style: " << message << "\n";
    }
    return condition;
}

bool matches(std::string_view text, const PropertyRegistry& registry) {
    const auto parsed = parse_supports_condition(text);
    return parsed.ok && evaluate_supports(parsed.condition, registry);
}

std::string expanded(const PropertyRegistry& registry, const char* shorthand, const char* value,
                     const char* longhand) {
    const auto result = registry.expand(Declaration{shorthand, value, false, 0});
    for (const Declaration& declaration : result.declarations) {
        if (declaration.property == longhand) {
            return declaration.value;
        }
    }
    return "<missing>";
}

} // namespace

int main() {
    const PropertyRegistry registry;

    // 1. The new longhands exist with their CSS initial values; `grid-area` is a shorthand.
    const auto* auto_columns = registry.find("grid-auto-columns");
    const auto* auto_rows = registry.find("grid-auto-rows");
    const auto* areas = registry.find("grid-template-areas");
    if (!expect(auto_columns != nullptr && auto_columns->initial == "auto",
                "auto-columns initial") ||
        !expect(auto_rows != nullptr && auto_rows->initial == "auto", "auto-rows initial") ||
        !expect(areas != nullptr && areas->initial == "none", "template-areas initial") ||
        !expect(registry.supported("grid-area") && registry.find("grid-area") == nullptr,
                "grid-area is a shorthand")) {
        return 1;
    }

    // 2. Named lines in a template: names before a track name the line it starts, adjacent groups
    //    merge, and the final line gets the names after the last track.
    const auto named = parse_grid_template("[full-start a] 100px [b] [c] 1fr [full-end]");
    if (!expect(named.valid && named.tracks.size() == 2, "named template is valid") ||
        !expect(named.line_names.size() == 3, "one name list per line") ||
        !expect(named.line_names[0].size() == 2 && named.line_names[0][0] == "full-start" &&
                    named.line_names[0][1] == "a",
                "names before the first track") ||
        !expect(named.line_names[1].size() == 2 && named.line_names[1][0] == "b" &&
                    named.line_names[1][1] == "c",
                "adjacent groups merge") ||
        !expect(named.line_names[2].size() == 1 && named.line_names[2][0] == "full-end",
                "names after the last track") ||
        !expect(!parse_grid_template("[a]").valid, "names alone are not a template") ||
        !expect(!parse_grid_template("[span] 1fr").valid, "span is not a line name") ||
        !expect(!parse_grid_template("[1a] 1fr").valid, "a name cannot start with a digit")) {
        return 2;
    }
    const auto repeated = parse_grid_template("repeat(2, [col] 50px [gap]) [end]");
    if (!expect(repeated.valid && repeated.tracks.size() == 2, "repeat with names") ||
        !expect(repeated.line_names.size() == 3, "repeat line list") ||
        !expect(repeated.line_names[0].size() == 1 && repeated.line_names[0][0] == "col",
                "first repetition start") ||
        !expect(repeated.line_names[1].size() == 2 && repeated.line_names[1][0] == "gap" &&
                    repeated.line_names[1][1] == "col",
                "repetitions share the line between them") ||
        !expect(repeated.line_names[2].size() == 2 && repeated.line_names[2][0] == "gap" &&
                    repeated.line_names[2][1] == "end",
                "the last repetition ends on the trailing names")) {
        return 3;
    }

    // 3. fit-content(): a length or percentage limit rides in the max size.
    const auto fit = parse_grid_template("fit-content(120px) fit-content(25%)");
    if (!expect(fit.valid && fit.tracks.size() == 2, "fit-content parses") ||
        !expect(fit.tracks[0].max.kind == GridTrackKind::FitContent &&
                    fit.tracks[0].max.value == 120.0f,
                "fit-content length limit") ||
        !expect(fit.tracks[0].min.kind == GridTrackKind::Auto, "fit-content min is auto") ||
        !expect(fit.tracks[1].max.kind == GridTrackKind::FitContent &&
                    fit.tracks[1].max.unit == tessera::ui::style::GridLengthUnit::None &&
                    fit.tracks[1].max.value == 25.0f,
                "fit-content percentage limit") ||
        !expect(!parse_grid_template("fit-content(1fr)").valid, "fit-content takes no fr") ||
        !expect(!parse_grid_template("fit-content()").valid, "fit-content needs a limit") ||
        !expect(!parse_grid_template("minmax(10px, fit-content(20px))").valid,
                "fit-content is not allowed in minmax")) {
        return 4;
    }

    // 4. grid-auto-columns/rows: a track-size list, no repeat, no names, no none.
    if (!expect(parse_grid_auto_tracks("auto").valid, "auto") ||
        !expect(parse_grid_auto_tracks("30px minmax(10px, 1fr) fit-content(5em)").tracks.size() ==
                    3,
                "mixed list") ||
        !expect(!parse_grid_auto_tracks("none").valid, "none is not a track size") ||
        !expect(!parse_grid_auto_tracks("repeat(2, 1fr)").valid, "repeat is not allowed") ||
        !expect(!parse_grid_auto_tracks("[a] 1fr").valid, "names are not allowed") ||
        !expect(!parse_grid_auto_tracks("").valid, "empty is invalid")) {
        return 5;
    }

    // 5. grid-template-areas: one rectangle per name, null cells, and the rejection rules.
    const auto grid = parse_grid_areas("\"head head .\" \"side main main\" 'side foot foot'");
    if (!expect(grid.valid && grid.rows == 3 && grid.columns == 3, "area grid size") ||
        !expect(grid.areas.size() == 4, "four areas") ||
        !expect(grid.areas[0].name == "head" && grid.areas[0].row_start == 1 &&
                    grid.areas[0].row_end == 2 && grid.areas[0].column_start == 1 &&
                    grid.areas[0].column_end == 3,
                "head rectangle") ||
        !expect(grid.areas[1].name == "side" && grid.areas[1].row_start == 2 &&
                    grid.areas[1].row_end == 4 && grid.areas[1].column_end == 2,
                "side spans two rows") ||
        !expect(parse_grid_areas("none").valid && parse_grid_areas("none").areas.empty(),
                "none is valid") ||
        !expect(!parse_grid_areas("\"a b\" \"a\"").valid, "rows must have equal cell counts") ||
        !expect(!parse_grid_areas("\"a b\" \"b a\"").valid, "an L or split area is rejected") ||
        !expect(!parse_grid_areas("\"a . a\"").valid, "a gap inside an area is rejected") ||
        !expect(!parse_grid_areas("a b").valid, "unquoted rows are rejected") ||
        !expect(!parse_grid_areas("\"a b").valid, "an unterminated string is rejected") ||
        !expect(!parse_grid_areas("\"\"").valid, "an empty row is rejected")) {
        return 6;
    }

    // 6. Line values with names and `span <name>`.
    const auto by_name = parse_grid_line("sidebar");
    const auto counted = parse_grid_line("col 2 / span 3");
    const auto swapped = parse_grid_line("2 col / span 2 col");
    const auto named_span = parse_grid_line("span 2 col");
    if (!expect(by_name.valid && by_name.start_name == "sidebar" && by_name.end_name == "sidebar",
                "a lone name names both ends") ||
        !expect(counted.valid && counted.start_name == "col" && counted.start == 2 &&
                    counted.span == 3,
                "name with an occurrence") ||
        !expect(swapped.valid && swapped.start_name == "col" && swapped.start == 2 &&
                    swapped.span_name == "col" && swapped.span == 2,
                "integer before the name, span with a name") ||
        !expect(named_span.valid && named_span.span == 2 && named_span.span_name == "col",
                "span count and name") ||
        !expect(parse_grid_line("a / b").valid && parse_grid_line("a / b").end_name == "b",
                "name / name") ||
        !expect(parse_grid_line("2 a").end_name.empty(), "a numbered name leaves the end auto") ||
        !expect(!parse_grid_line("span").valid, "span alone is invalid") ||
        !expect(!parse_grid_line("a b").valid, "two names are invalid") ||
        !expect(!parse_grid_line("0 a").valid, "a zero occurrence is invalid") ||
        !expect(!parse_grid_line("span 0 a").valid, "a zero span is invalid") ||
        !expect(parse_grid_line("span a / span b").valid,
                "of two named spans the end one is dropped")) {
        return 7;
    }

    // 7. grid-auto-flow with dense.
    const auto flow = parse_grid_auto_flow("column dense");
    if (!expect(flow.valid && flow.column && flow.dense, "column dense") ||
        !expect(parse_grid_auto_flow("dense").valid && !parse_grid_auto_flow("dense").column,
                "dense alone is row dense") ||
        !expect(parse_grid_auto_flow("dense row").valid, "dense before the axis") ||
        !expect(!parse_grid_auto_flow("row column").valid, "two axes") ||
        !expect(!parse_grid_auto_flow("dense dense").valid, "dense twice") ||
        !expect(!parse_grid_auto_flow("").valid, "empty") ||
        !expect(!parse_grid_auto_flow("sparse").valid, "unknown keyword")) {
        return 8;
    }

    // 8. grid-area expands to grid-row and grid-column.
    if (!expect(expanded(registry, "grid-area", "header", "grid-row") == "header / header",
                "area name row") ||
        !expect(expanded(registry, "grid-area", "header", "grid-column") == "header / header",
                "area name column") ||
        !expect(expanded(registry, "grid-area", "1 / 2 / 3 / 4", "grid-row") == "1 / 3",
                "four numbers: row") ||
        !expect(expanded(registry, "grid-area", "1 / 2 / 3 / 4", "grid-column") == "2 / 4",
                "four numbers: column") ||
        !expect(expanded(registry, "grid-area", "2 / 3", "grid-row") == "2 / auto",
                "two numbers: row") ||
        !expect(expanded(registry, "grid-area", "2 / 3", "grid-column") == "3 / auto",
                "two numbers: column") ||
        !expect(expanded(registry, "grid-area", "a / b / span 2", "grid-row") == "a / span 2",
                "span row end") ||
        !expect(expanded(registry, "grid-area", "a / b / span 2", "grid-column") == "b / b",
                "column end copies the start name")) {
        return 9;
    }
    const auto bad_area = registry.expand(Declaration{"grid-area", "1 / 2 / 3 / 4 / 5", false, 3});
    const auto bad_side = registry.expand(Declaration{"grid-area", "1 / 0", false, 4});
    if (!expect(bad_area.declarations.empty() && bad_area.diagnostics.size() == 1,
                "five parts are dropped with a diagnostic") ||
        !expect(bad_side.declarations.empty() && bad_side.diagnostics.size() == 1,
                "an invalid part is dropped with a diagnostic")) {
        return 10;
    }

    // 9. @supports answers match the validator for every new form.
    if (!expect(matches("(grid-auto-rows: 30px)", registry), "supports auto-rows") ||
        !expect(matches("(grid-auto-columns: minmax(10px, 1fr))", registry),
                "supports auto-columns") ||
        !expect(!matches("(grid-auto-columns: none)", registry), "auto-columns none unsupported") ||
        !expect(matches("(grid-template-columns: [a] fit-content(10px))", registry),
                "supports names and fit-content") ||
        !expect(matches("(grid-template-areas: \"a b\")", registry), "supports areas") ||
        !expect(!matches("(grid-template-areas: \"a b\" \"b a\")", registry),
                "non-rectangular areas unsupported") ||
        !expect(matches("(grid-area: header)", registry), "supports grid-area") ||
        !expect(!matches("(grid-area: 1 / 2 / 3 / 4 / 5)", registry),
                "five-part grid-area unsupported") ||
        !expect(matches("(grid-row: span 2 sidebar)", registry), "supports span name") ||
        !expect(matches("(grid-auto-flow: column dense)", registry), "supports column dense")) {
        return 11;
    }

    // 10. The new longhands pass the declaration validator and bad values are reported.
    const auto good =
        registry.expand(Declaration{"grid-template-areas", "\"a b\" \"c d\"", false, 0});
    const auto bad = registry.expand(Declaration{"grid-template-areas", "\"a b\" \"a\"", false, 5});
    const auto bad_auto =
        registry.expand(Declaration{"grid-auto-rows", "repeat(2, 1fr)", false, 6});
    if (!expect(good.diagnostics.empty() && good.declarations.size() == 1,
                "areas declaration kept") ||
        !expect(bad.declarations.empty() && bad.diagnostics.size() == 1 &&
                    bad.diagnostics[0].offset == 5,
                "bad areas dropped") ||
        !expect(bad_auto.declarations.empty() && bad_auto.diagnostics.size() == 1,
                "bad auto tracks dropped")) {
        return 12;
    }

    // 11. A quoted area grid survives the stylesheet parser, quotes included.
    const auto sheet = tessera::ui::style::parse_stylesheet(
        ".g { grid-template-areas: \"head head\" \"side main\"; grid-area: head; }");
    bool found_areas = false;
    if (!sheet.rules.empty()) {
        for (const Declaration& declaration : sheet.rules[0].declarations) {
            if (declaration.property == "grid-template-areas") {
                found_areas = parse_grid_areas(declaration.value).valid;
            }
        }
    }
    if (!expect(found_areas, "parsed stylesheet keeps the area strings")) {
        return 13;
    }

    // 12. grid-template sets rows, columns and areas, names and sizes included (V-28). Chromium
    // computes the same three longhands for these values.
    const auto templated = [&](const char* value, const char* rows, const char* columns,
                               const char* areas) {
        return expanded(registry, "grid-template", value, "grid-template-rows") == rows &&
               expanded(registry, "grid-template", value, "grid-template-columns") == columns &&
               expanded(registry, "grid-template", value, "grid-template-areas") == areas;
    };
    if (!expect(templated("none", "none", "none", "none"), "grid-template none") ||
        !expect(templated("40px 1fr / minmax(0, 1fr) 320px", "40px 1fr", "minmax(0, 1fr) 320px",
                          "none"),
                "rows / columns") ||
        !expect(templated("\"head side\" \"main side\" / minmax(0, 1fr) 320px", "auto auto",
                          "minmax(0, 1fr) 320px", "\"head side\" \"main side\""),
                "areas with columns") ||
        !expect(templated("[top] \"a\" 40px [mid] [mid2] \"b\" [end]",
                          "[top] 40px [mid mid2] auto [end]", "none", "\"a\" \"b\""),
                "line names, a sized row and an unsized one") ||
        !expect(matches("(grid-template: \"a\" 1fr / 1fr)", registry), "supports grid-template") ||
        !expect(!matches("(grid-template: 1fr)", registry), "one list is not a template") ||
        !expect(!matches("(grid-template: \"a b\" \"a\" / 1fr)", registry), "uneven rows")) {
        return 14;
    }

    tessera::testing::out() << "grid_extras_style: ok\n";
    return 0;
}
