// SPDX-License-Identifier: MIT
//
// The CSS UI / Images / Will Change / anchor-position properties of issue #1311: `outline` and its
// shorthand, `caret-color`, `accent-color`, `scrollbar-width`, `scrollbar-color`, `will-change`,
// `resize`, `appearance`, `object-fit`, `object-position`, `touch-action`, `anchor-name` and
// `position-anchor`. Grammar, expansion, inheritance and `@supports` all answer from one validator.

#include "tessera/foundation/value/outline_values.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/supports.hpp"

#include <string>

namespace {

using namespace tessera::ui::style;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

const PropertyRegistry registry;

PropertyExpansionResult expand(const std::string& property, const std::string& value) {
    return registry.expand(Declaration{property, value, false, 0});
}

bool accepts(const std::string& property, const std::string& value) {
    const PropertyExpansionResult result = expand(property, value);
    return result.diagnostics.empty() && !result.declarations.empty();
}

std::string value_of(const PropertyExpansionResult& result, const std::string& property) {
    for (const Declaration& declaration : result.declarations) {
        if (declaration.property == property) {
            return declaration.value;
        }
    }
    return "<none>";
}

bool supported(const std::string& condition) {
    const SupportsParseResult parsed = parse_supports_condition(condition);
    return parsed.ok && evaluate_supports(parsed.condition, registry);
}

} // namespace

int main() {
    // Grammar helpers.
    check(parse_outline_width("thin") == 1.0f && parse_outline_width("medium") == 3.0f &&
              parse_outline_width("thick") == 5.0f,
          "outline-width keywords");
    check(parse_outline_width("2px") == 2.0f && parse_outline_width("0") == 0.0f,
          "outline-width px and bare zero");
    check(!parse_outline_width("-1px") && !parse_outline_width("2em") && !parse_outline_width("2"),
          "outline-width rejects negative, em and bare non-zero numbers");
    check(parse_outline_offset("-3px") == -3.0f, "outline-offset may be negative");
    check(is_outline_style_keyword("auto") && is_outline_style_keyword("DOUBLE") &&
              !is_outline_style_keyword("hidden"),
          "outline-style takes the border styles except hidden");
    check(outline_style_paints("solid") && !outline_style_paints("none"),
          "only none does not paint");

    // Longhands.
    check(accepts("outline-width", "3px") && !accepts("outline-width", "wide"), "outline-width");
    check(accepts("outline-style", "dashed") && !accepts("outline-style", "hidden"),
          "outline-style");
    check(accepts("outline-color", "currentColor") && accepts("outline-color", "#f00") &&
              !accepts("outline-color", "notacolor"),
          "outline-color");
    check(accepts("outline-offset", "-2px") && !accepts("outline-offset", "2%"), "outline-offset");
    check(accepts("caret-color", "auto") && accepts("caret-color", "red") &&
              !accepts("caret-color", "12px"),
          "caret-color");
    check(accepts("accent-color", "auto") && accepts("accent-color", "#123456"), "accent-color");
    check(accepts("scrollbar-width", "thin") && !accepts("scrollbar-width", "wide"),
          "scrollbar-width");
    check(accepts("scrollbar-color", "auto") && accepts("scrollbar-color", "red blue") &&
              accepts("scrollbar-color", "rgb(1 2 3) #fff") && !accepts("scrollbar-color", "red"),
          "scrollbar-color");
    check(accepts("will-change", "transform, opacity") && accepts("will-change", "auto") &&
              !accepts("will-change", "none") && !accepts("will-change", "auto, transform"),
          "will-change");
    check(accepts("interpolate-size", "numeric-only") &&
              accepts("interpolate-size", "allow-keywords") &&
              !accepts("interpolate-size", "auto") &&
              !accepts("interpolate-size", "numeric-only allow-keywords"),
          "interpolate-size");
    check(accepts("resize", "both") && !accepts("resize", "diagonal"), "resize");
    check(accepts("touch-action", "auto") && accepts("touch-action", "none") &&
              accepts("touch-action", "manipulation") &&
              accepts("touch-action", "pan-y pinch-zoom") && !accepts("touch-action", "pan-zoom") &&
              !accepts("touch-action", "auto pan-x"),
          "touch-action");
    check(accepts("appearance", "none") && accepts("appearance", "button") &&
              !accepts("appearance", "fancy"),
          "appearance");
    check(accepts("object-fit", "cover") && accepts("object-fit", "scale-down") &&
              !accepts("object-fit", "stretch"),
          "object-fit");
    check(accepts("object-position", "50% 50%") &&
              accepts("object-position", "left 10px top 5px") &&
              !accepts("object-position", "nowhere!"),
          "object-position");
    check(accepts("anchor-name", "none") && accepts("anchor-name", "--foo") &&
              accepts("anchor-name", "--a, --b") && !accepts("anchor-name", "--") &&
              !accepts("anchor-name", "foo") && !accepts("anchor-name", "none, --a"),
          "anchor-name");
    check(accepts("position-anchor", "auto") && accepts("position-anchor", "--foo") &&
              !accepts("position-anchor", "--") && !accepts("position-anchor", "foo"),
          "position-anchor");

    // The shorthand always writes the three longhands and resets the omitted ones.
    {
        const PropertyExpansionResult result = expand("outline", "2px dashed red");
        check(result.diagnostics.empty() && result.declarations.size() == 3,
              "outline expands to 3");
        check(value_of(result, "outline-width") == "2px" &&
                  value_of(result, "outline-style") == "dashed" &&
                  value_of(result, "outline-color") == "red",
              "outline longhand values, in any order");
        const PropertyExpansionResult reordered = expand("outline", "red solid thin");
        check(value_of(reordered, "outline-width") == "thin" &&
                  value_of(reordered, "outline-style") == "solid" &&
                  value_of(reordered, "outline-color") == "red",
              "outline components are order-free");
        const PropertyExpansionResult only_width = expand("outline", "2px");
        check(value_of(only_width, "outline-style") == "none" &&
                  value_of(only_width, "outline-color") == "currentColor",
              "an omitted style resets to none and an omitted colour to currentColor");
        check(value_of(expand("outline", "none"), "outline-style") == "none", "outline: none");
        check(value_of(expand("outline", "rgb(0 0 0 / 50%) solid"), "outline-color") ==
                  "rgb(0 0 0 / 50%)",
              "a functional colour stays one component");
        check(!expand("outline", "2px 3px").diagnostics.empty() &&
                  expand("outline", "2px 3px").declarations.empty(),
              "two widths drop the declaration");
        check(!accepts("outline", "2px solid dotted") && !accepts("outline", "") &&
                  !accepts("outline", "1em solid"),
              "bad outline shorthands are rejected whole");
        check(value_of(expand("outline", "2px solid"), "outline-offset") == "<none>",
              "outline-offset is not part of the shorthand");
    }

    // Initial values, inheritance.
    const auto info = [](const char* name) { return registry.find(name); };
    check(info("outline-style") != nullptr && info("outline-style")->initial == "none",
          "outline-style starts as none");
    check(info("outline-width")->initial == "medium" && info("outline-offset")->initial == "0",
          "outline-width and offset initial values");
    check(info("caret-color")->inherited && info("accent-color")->inherited &&
              info("scrollbar-color")->inherited && info("interpolate-size")->inherited,
          "caret-color, accent-color, scrollbar-color and interpolate-size inherit");
    check(!info("outline-color")->inherited && !info("will-change")->inherited &&
              !info("resize")->inherited && !info("object-fit")->inherited &&
              !info("scrollbar-width")->inherited && !info("touch-action")->inherited &&
              !info("anchor-name")->inherited && !info("position-anchor")->inherited,
          "the others do not");
    check(is_inherited_property("caret-color") && is_inherited_property("accent-color") &&
              is_inherited_property("scrollbar-color") && !is_inherited_property("outline-color"),
          "the cascade's inheritance list agrees");

    // @supports is as strict as the declaration.
    check(supported("(outline: 2px solid red)") && !supported("(outline: 2px 3px)"),
          "@supports outline");
    check(supported("(outline-offset: -2px)") && !supported("(outline-offset: 2em)"),
          "@supports outline-offset");
    check(supported("(caret-color: red)") && !supported("(caret-color: 3px)"),
          "@supports caret-color");
    check(supported("(object-fit: cover)") && !supported("(object-fit: nonsense)"),
          "@supports object-fit");
    check(supported("(will-change: transform)") && supported("(scrollbar-width: none)"),
          "@supports will-change and scrollbar-width");
    check(supported("(interpolate-size: allow-keywords)") &&
              !supported("(interpolate-size: auto)"),
          "@supports interpolate-size");
    check(supported("(touch-action: pan-y)") && !supported("(touch-action: pan-zoom)"),
          "@supports touch-action");
    check(supported("(anchor-name: --x)") && !supported("(anchor-name: foo)") &&
              supported("(position-anchor: --x)") && !supported("(position-anchor: foo)"),
          "@supports anchor-name and position-anchor");

    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "ui_misc_style: ok\n";
    return 0;
}
