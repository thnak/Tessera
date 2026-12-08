// SPDX-License-Identifier: MIT

// Slice 7 style coverage, split from lowering_nodes_tests.cpp: custom property keys and the style
// rows that used to be missing from the schema table.

#include "lowering_nodes_test_util.hpp"

#include <string>

namespace {

using namespace lowering_nodes_test;

// A `<dashed-ident>` custom property key is a passthrough (subset 10.3): it is not a style table
// row, its name is kept verbatim (CSS custom idents are case-sensitive), and a number value stays
// a bare number because the using property adds the unit.
void test_style_custom_property_keys() {
    const auto fixture = parse(
        component("  const [h, setH] = useState<string>(\"1\");\n",
                  "<View style={{ \"--control-height\": \"40px\", \"--gap\": 8, \"--pad-x\": h, "
                  "backgroundColor: \"red\" }} />"));
    const auto result = lower(*fixture);
    check(result.has_value(), "custom property keys lower: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check_eq(expr_text(root.style.at("--control-height").get()),
             "{\"kind\":\"literal\",\"value\":\"40px\"}", "a custom property keeps its name");
    check_eq(expr_text(root.style.at("--gap").get()), "{\"kind\":\"literal\",\"value\":8}",
             "a custom property number is not px-suffixed");
    check_eq(expr_text(root.style.at("--pad-x").get()), "{\"kind\":\"ref\",\"id\":\"state::h\"}",
             "a custom property value may be an expression");
    check_eq(expr_text(root.style.at("background-color").get()),
             "{\"kind\":\"literal\",\"value\":\"red\"}",
             "a table longhand in the same object still works");
}

// Issue #272: the schema style table was frozen at 73 rows while the registry grew, so keys the
// engine accepts in a stylesheet were rejected in a JSX inline `style` object. These are the keys
// that used to be missing, one per group the registry grew (paint, grid, scroll, interaction,
// animation, logical direction), plus the `length`/`number` rule for the new rows.
void test_style_rows_that_used_to_be_missing() {
    const auto fixture = parse(component(
        "", "<View style={{ pointerEvents: \"none\", aspectRatio: 2, boxShadow: \"2px 2px\", "
            "transformOrigin: \"0 0\", zIndex: 2, gridColumn: \"1 / 3\", "
            "scrollBehavior: \"smooth\", animationDuration: 2, transitionDelay: 0.5, "
            "marginInlineStart: 4 }} />"));
    const auto result = lower(*fixture);
    check(result.has_value(),
          "the rows added by issue #272 lower: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    // `number` rows must keep a bare number (no `px`); `length` rows must take it.
    constexpr struct {
        const char* property;
        const char* expected;
    } kExpected[] = {
        {"pointer-events", "{\"kind\":\"literal\",\"value\":\"none\"}"},
        {"aspect-ratio", "{\"kind\":\"literal\",\"value\":2}"},
        {"z-index", "{\"kind\":\"literal\",\"value\":2}"},
        {"animation-duration", "{\"kind\":\"literal\",\"value\":2}"},
        {"transition-delay", "{\"kind\":\"literal\",\"value\":0.5}"},
        {"margin-inline-start", "{\"kind\":\"literal\",\"value\":\"4px\"}"},
        {"box-shadow", "{\"kind\":\"literal\",\"value\":\"2px 2px\"}"},
        {"transform-origin", "{\"kind\":\"literal\",\"value\":\"0 0\"}"},
        {"grid-column", "{\"kind\":\"literal\",\"value\":\"1 / 3\"}"},
        {"scroll-behavior", "{\"kind\":\"literal\",\"value\":\"smooth\"}"},
    };
    for (const auto& expected : kExpected) {
        const auto found = result->component.root.style.find(expected.property);
        check(found != result->component.root.style.end(),
              std::string("the IR carries `") + expected.property + "`");
        if (found != result->component.root.style.end()) {
            check_eq(expr_text(found->second.get()), expected.expected,
                     std::string("the IR value of `") + expected.property + "`");
        }
    }
}

} // namespace

int main() {
    test_style_custom_property_keys();
    test_style_rows_that_used_to_be_missing();
    return finish("lowering style keys tests");
}
