// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/supports.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::ui::style::CascadeTable;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::Declaration;
using tessera::ui::style::PropertyExpansionResult;
using tessera::ui::style::PropertyId;
using tessera::ui::style::PropertyRegistry;
using tessera::ui::style::StyleDiagnosticKind;
using tessera::ui::style::StyleNode;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "property_registry: " << message << "\n";
    }
    return condition;
}

const Declaration* find_declaration(const PropertyExpansionResult& result,
                                    std::string_view property) {
    for (const Declaration& declaration : result.declarations) {
        if (declaration.property == property) {
            return &declaration;
        }
    }
    return nullptr;
}

bool decl_is(const PropertyExpansionResult& result, std::string_view property,
             std::string_view value) {
    const Declaration* declaration = find_declaration(result, property);
    return declaration != nullptr && declaration->value == value;
}

bool value_is(const ComputedStyle& style, const char* property, std::string_view expected) {
    const auto value = style.find(property);
    return value != nullptr && *value == expected;
}

} // namespace

int main() {
    PropertyRegistry registry;

    const auto* color = registry.find("color");
    const auto* display = registry.find("display");
    if (!expect(color != nullptr && color->inherited && color->initial == "black", "color info") ||
        !expect(display != nullptr && !display->inherited && display->initial == "inline",
                "display info") ||
        !expect(registry.find("unknown") == nullptr, "unknown property") ||
        !expect(registry.supported("--token"), "custom property supported") ||
        !expect(registry.supported("margin"), "shorthand supported") ||
        !expect(!registry.supported("text-emphasis"), "unsupported shorthand") ||
        !expect(registry.longhands("margin") != nullptr &&
                    registry.longhands("margin")->size() == 4,
                "margin longhands") ||
        !expect(registry.longhands("color") == nullptr, "longhand has no expansion")) {
        return 1;
    }

    PropertyExpansionResult result =
        registry.expand(Declaration{"margin", "1px 2px 3px 4px", true, 7});
    if (!expect(result.diagnostics.empty(), "margin diagnostics") ||
        !expect(result.declarations.size() == 4, "margin count") ||
        !expect(decl_is(result, "margin-top", "1px"), "margin top") ||
        !expect(decl_is(result, "margin-right", "2px"), "margin right") ||
        !expect(decl_is(result, "margin-bottom", "3px"), "margin bottom") ||
        !expect(decl_is(result, "margin-left", "4px"), "margin left") ||
        !expect(result.declarations[0].important && result.declarations[0].offset == 7,
                "margin metadata")) {
        return 2;
    }

    result = registry.expand(Declaration{"padding", "1px 2px", false, 0});
    if (!expect(decl_is(result, "padding-top", "1px"), "padding top") ||
        !expect(decl_is(result, "padding-right", "2px"), "padding right") ||
        !expect(decl_is(result, "padding-bottom", "1px"), "padding bottom") ||
        !expect(decl_is(result, "padding-left", "2px"), "padding left")) {
        return 3;
    }

    result = registry.expand(Declaration{"inset", "0", false, 0});
    if (!expect(decl_is(result, "top", "0") && decl_is(result, "right", "0") &&
                    decl_is(result, "bottom", "0") && decl_is(result, "left", "0"),
                "inset expansion")) {
        return 4;
    }

    result = registry.expand(Declaration{"border-radius", "1px 2px 3px 4px", false, 0});
    if (!expect(decl_is(result, "border-top-left-radius", "1px"), "radius top-left") ||
        !expect(decl_is(result, "border-top-right-radius", "2px"), "radius top-right") ||
        !expect(decl_is(result, "border-bottom-right-radius", "3px"), "radius bottom-right") ||
        !expect(decl_is(result, "border-bottom-left-radius", "4px"), "radius bottom-left")) {
        return 5;
    }

    result = registry.expand(Declaration{"gap", "4px 6px", false, 0});
    if (!expect(decl_is(result, "row-gap", "4px") && decl_is(result, "column-gap", "6px"),
                "gap expansion")) {
        return 6;
    }

    result = registry.expand(Declaration{"overflow", "hidden auto", false, 0});
    if (!expect(decl_is(result, "overflow-x", "hidden") && decl_is(result, "overflow-y", "auto"),
                "overflow expansion")) {
        return 7;
    }

    result = registry.expand(Declaration{"place-items", "center stretch", false, 0});
    if (!expect(decl_is(result, "align-items", "center") &&
                    decl_is(result, "justify-items", "stretch"),
                "place-items expansion")) {
        return 8;
    }

    result = registry.expand(Declaration{"flex", "1", false, 0});
    if (!expect(decl_is(result, "flex-grow", "1") && decl_is(result, "flex-shrink", "1") &&
                    decl_is(result, "flex-basis", "0%"),
                "flex one value")) {
        return 9;
    }

    result = registry.expand(Declaration{"flex", "1 0 10px", false, 0});
    if (!expect(decl_is(result, "flex-grow", "1") && decl_is(result, "flex-shrink", "0") &&
                    decl_is(result, "flex-basis", "10px"),
                "flex three values")) {
        return 10;
    }

    result = registry.expand(Declaration{"flex", "auto", false, 0});
    if (!expect(decl_is(result, "flex-grow", "1") && decl_is(result, "flex-shrink", "1") &&
                    decl_is(result, "flex-basis", "auto"),
                "flex auto")) {
        return 11;
    }

    result = registry.expand(Declaration{"margin", "1px 2px 3px 4px 5px", false, 0});
    if (!expect(result.declarations.empty(), "invalid margin declarations") ||
        !expect(result.diagnostics.size() == 1, "invalid margin diagnostic") ||
        !expect(result.diagnostics[0].kind == StyleDiagnosticKind::InvalidShorthand,
                "invalid margin kind")) {
        return 12;
    }

    result = registry.expand(Declaration{"text-emphasis", "none", false, 0});
    if (!expect(result.declarations.empty(), "unsupported declarations") ||
        !expect(result.diagnostics.size() == 1, "unsupported diagnostic") ||
        !expect(result.diagnostics[0].kind == StyleDiagnosticKind::UnsupportedProperty,
                "unsupported kind")) {
        return 13;
    }

    // Recognised properties with value forms V1 does not implement are reported, and kept. An
    // `inset` box-shadow is implemented (issue #612), so it is kept with no diagnostic.
    result = registry.expand(Declaration{"box-shadow", "inset 0 0 4px #000", false, 5});
    if (!expect(result.declarations.size() == 1, "inset declaration is kept") ||
        !expect(result.diagnostics.empty(), "inset is a supported value")) {
        return 30;
    }
    result = registry.expand(Declaration{"box-shadow", "0 2px 4px rgba(0,0,0,.2)", false, 0});
    if (!expect(result.diagnostics.empty(), "an outer shadow is clean")) {
        return 31;
    }
    result = registry.expand(Declaration{"transform", "translate3d(1px, 2px, 3px)", false, 0});
    if (!expect(result.diagnostics.size() == 1 &&
                    result.diagnostics[0].kind == StyleDiagnosticKind::UnsupportedValue,
                "3D transform is reported")) {
        return 32;
    }
    result = registry.expand(Declaration{"transform", "rotate(10deg) scale(2)", false, 0});
    if (!expect(result.diagnostics.empty(), "2D transform is clean")) {
        return 33;
    }

    result = registry.expand(Declaration{"--Token", "value", false, 0});
    if (!expect(result.declarations.size() == 1, "custom declaration") ||
        !expect(result.declarations[0].property == "--Token", "custom case preserved")) {
        return 14;
    }

    result = registry.expand(Declaration{"Color", "red", false, 0});
    if (!expect(result.declarations.size() == 1, "longhand declaration") ||
        !expect(result.declarations[0].property == "color", "longhand normalized")) {
        return 15;
    }

    const PropertyExpansionResult many = registry.expand(
        {Declaration{"padding", "1px", false, 0}, Declaration{"text-emphasis", "none", false, 0}});
    if (!expect(many.declarations.size() == 4, "vector expansion declarations") ||
        !expect(many.diagnostics.size() == 1, "vector expansion diagnostics")) {
        return 16;
    }

    const ComputedStyle initial = registry.initial_style();
    if (!expect(value_is(initial, "display", "inline"), "initial display") ||
        !expect(value_is(initial, "color", "black"), "initial color") ||
        !expect(value_is(initial, "margin-top", "0"), "initial margin") ||
        !expect(value_is(initial, "font-size", "16px"), "initial font-size") ||
        !expect(value_is(initial, "opacity", "1"), "initial opacity")) {
        return 17;
    }

    ComputedStyle parent;
    parent.set("color", "red");
    parent.set("font-size", "20px");
    parent.set("width", "100px");
    CascadeTable child_cascade;
    child_cascade.add({"color", "blue", false, tessera::ui::style::Origin::Author, {}, 1});
    const ComputedStyle child = registry.compute_with_initial(&parent, child_cascade);
    if (!expect(value_is(child, "color", "rgb(0, 0, 255)"), "computed child color") ||
        !expect(value_is(child, "font-size", "20px"), "computed inherited font") ||
        !expect(value_is(child, "display", "inline"), "computed initial display") ||
        !expect(value_is(child, "width", "auto"), "computed initial width") ||
        !expect(value_is(child, "margin-top", "0"), "computed initial margin")) {
        return 18;
    }

    StyleNode card;
    card.set_tag("div");
    card.set_classes({"card"});
    const auto compiled = compile_stylesheet(".card { margin: 4px; unknown-prop: 1; }");
    if (!expect(compiled.rules().size() == 1, "compiled rule") ||
        !expect(compiled.index().size() == 1, "compiled index") ||
        !expect(compiled.diagnostics().size() == 1, "compiled diagnostic") ||
        !expect(compiled.diagnostics()[0].kind == StyleDiagnosticKind::UnsupportedProperty,
                "compiled diagnostic kind")) {
        return 19;
    }

    const ComputedStyle compiled_style = compiled.compute(card, nullptr);
    if (!expect(value_is(compiled_style, "margin-top", "4px"), "compiled margin") ||
        !expect(value_is(compiled_style, "display", "inline"), "compiled initial display") ||
        !expect(!compiled_style.contains("unknown-prop"), "unsupported not computed")) {
        return 20;
    }

    // `window-backdrop` (glass-v1.md section 2/6): an ordinary non-inherited property with the
    // initial `none`, whose five keywords are the whole grammar. An invalid value drops the
    // declaration and is reported once, so an unparseable string never reaches the window request.
    {
        const auto* backdrop = registry.find("window-backdrop");
        if (!expect(backdrop != nullptr && !backdrop->inherited && backdrop->initial == "none",
                    "window-backdrop info") ||
            !expect(registry.supported("window-backdrop"), "window-backdrop supported")) {
            return 21;
        }
        for (const char* value : {"none", "auto", "mica", "acrylic", "blur"}) {
            const PropertyExpansionResult expanded =
                registry.expand(Declaration{"window-backdrop", value, false, 0});
            if (!expect(expanded.diagnostics.empty() && decl_is(expanded, "window-backdrop", value),
                        "window-backdrop keyword accepted")) {
                return 22;
            }
        }
        const PropertyExpansionResult invalid =
            registry.expand(Declaration{"window-backdrop", "frosted", false, 4});
        if (!expect(invalid.declarations.empty(), "invalid window-backdrop dropped") ||
            !expect(invalid.diagnostics.size() == 1, "invalid window-backdrop diagnostic") ||
            !expect(invalid.diagnostics[0].kind == StyleDiagnosticKind::UnsupportedValue,
                    "invalid window-backdrop kind") ||
            !expect(invalid.diagnostics[0].offset == 4, "invalid window-backdrop offset")) {
            return 23;
        }
        const PropertyExpansionResult two_values =
            registry.expand(Declaration{"window-backdrop", "mica acrylic", false, 0});
        if (!expect(two_values.declarations.empty() && two_values.diagnostics.size() == 1,
                    "two window-backdrop values rejected")) {
            return 24;
        }
        if (!expect(value_is(registry.initial_style(), "window-backdrop", "none"),
                    "initial window-backdrop")) {
            return 25;
        }
    }

    // The V1 interaction properties (issue #247, stylesheet-v1 section 11): `pointer-events` and
    // `user-select` inherit; `aspect-ratio` is per box. This is the registry half of the spec
    // matrix, so the three must be findable with exactly these initial values.
    {
        struct ExpectedProperty {
            const char* name;
            const char* initial;
            bool inherited;
        };
        constexpr ExpectedProperty kInteraction[] = {
            {"pointer-events", "auto", true},
            {"user-select", "auto", true},
            {"aspect-ratio", "auto", false},
        };
        for (const ExpectedProperty& expected : kInteraction) {
            const auto* info = registry.find(expected.name);
            if (!expect(info != nullptr, "interaction property is registered") ||
                !expect(registry.supported(expected.name), "interaction property is supported") ||
                !expect(info->initial == expected.initial, "interaction initial value") ||
                !expect(info->inherited == expected.inherited, "interaction inheritance")) {
                return 34;
            }
        }
        // Unsupported value forms are reported once per rule + property and stay in the AST.
        result = registry.expand(Declaration{"pointer-events", "visiblePainted", false, 9});
        if (!expect(result.declarations.size() == 1, "unsupported pointer-events is kept") ||
            !expect(result.diagnostics.size() == 1, "unsupported pointer-events diagnostic") ||
            !expect(result.diagnostics[0].kind == StyleDiagnosticKind::UnsupportedValue,
                    "unsupported pointer-events kind") ||
            !expect(result.diagnostics[0].offset == 9, "unsupported pointer-events offset")) {
            return 35;
        }
        // An unknown keyword is reported and kept (`all` and `contain` are supported: issues
        // #279 and #1326 slice 3b moved them into the accepted list below).
        result = registry.expand(Declaration{"user-select", "bogus", false, 0});
        if (!expect(result.declarations.size() == 1 && result.diagnostics.size() == 1,
                    "unsupported user-select is reported and kept")) {
            return 36;
        }
        result = registry.expand(Declaration{"aspect-ratio", "wide", false, 0});
        if (!expect(result.declarations.size() == 1 && result.diagnostics.size() == 1,
                    "unsupported aspect-ratio is reported and kept")) {
            return 37;
        }
        for (const char* value : {"auto", "none"}) {
            result = registry.expand(Declaration{"pointer-events", value, false, 0});
            if (!expect(result.diagnostics.empty() && decl_is(result, "pointer-events", value),
                        "pointer-events keyword accepted")) {
                return 38;
            }
        }
        for (const char* value : {"auto", "none", "text", "all", "contain"}) {
            result = registry.expand(Declaration{"user-select", value, false, 0});
            if (!expect(result.diagnostics.empty() && decl_is(result, "user-select", value),
                        "user-select keyword accepted")) {
                return 39;
            }
        }
        for (const char* value : {"auto", "1", "2 / 1", "16 / 9"}) {
            result = registry.expand(Declaration{"aspect-ratio", value, false, 0});
            if (!expect(result.diagnostics.empty() && decl_is(result, "aspect-ratio", value),
                        "aspect-ratio value accepted")) {
                return 40;
            }
        }
    }

    // SVG paint properties (issue #1883 slice 6): inherited, empty initial values, closed grammars
    // shared by the validator and @supports, and the cascade/inheritance/currentColor/none paths.
    {
        for (const char* name : {"fill", "stroke", "stroke-width", "stroke-linecap"}) {
            const auto* info = registry.find(name);
            if (!expect(info != nullptr && info->initial.empty() && info->inherited,
                        "SVG paint property info") ||
                !expect(registry.supported(name), "SVG paint property supported")) {
                return 41;
            }
        }
        for (const char* value :
             {"red", "#0a0b0c", "rgb(1, 2, 3)", "none", "currentColor", "inherit", "var(--ink)"}) {
            for (const char* property : {"fill", "stroke"}) {
                result = registry.expand(Declaration{property, value, false, 0});
                if (!expect(result.diagnostics.empty() && decl_is(result, property, value),
                            "SVG paint color accepted")) {
                    return 42;
                }
            }
        }
        result = registry.expand(Declaration{"fill", "bogus", false, 6});
        if (!expect(result.declarations.empty() && result.diagnostics.size() == 1 &&
                        result.diagnostics[0].kind == StyleDiagnosticKind::UnsupportedValue &&
                        result.diagnostics[0].offset == 6,
                    "invalid SVG paint value is diagnosed and dropped")) {
            return 43;
        }
        for (const char* value : {"0", "2", "2.5px", "+3px"}) {
            result = registry.expand(Declaration{"stroke-width", value, false, 0});
            if (!expect(result.diagnostics.empty() && decl_is(result, "stroke-width", value),
                        "stroke-width value accepted")) {
                return 44;
            }
        }
        for (const char* value : {"-1", "-1px", "1em", "50%", "auto", "calc(1px + 2px)", "2 / 3"}) {
            result = registry.expand(Declaration{"stroke-width", value, false, 3});
            if (!expect(result.declarations.empty() && result.diagnostics.size() == 1 &&
                            result.diagnostics[0].kind == StyleDiagnosticKind::UnsupportedValue &&
                            result.diagnostics[0].offset == 3,
                        "invalid stroke-width is diagnosed and dropped")) {
                return 45;
            }
        }
        for (const char* value : {"butt", "round", "square", "Round"}) {
            result = registry.expand(Declaration{"stroke-linecap", value, false, 0});
            if (!expect(result.diagnostics.empty() && decl_is(result, "stroke-linecap", value),
                        "stroke-linecap keyword accepted")) {
                return 46;
            }
        }
        result = registry.expand(Declaration{"stroke-linecap", "flat", false, 0});
        if (!expect(result.declarations.empty() && result.diagnostics.size() == 1 &&
                        result.diagnostics[0].kind == StyleDiagnosticKind::UnsupportedValue,
                    "invalid stroke-linecap is diagnosed and dropped")) {
            return 47;
        }

        const auto supports = [&registry](std::string_view text) {
            const auto parsed = tessera::ui::style::parse_supports_condition(text);
            return parsed.ok && tessera::ui::style::evaluate_supports(parsed.condition, registry);
        };
        if (!expect(supports("(fill: red)") && supports("(stroke: none)") &&
                        supports("(stroke-width: 2px)") && supports("(stroke-linecap: round)"),
                    "@supports answers true for the SVG paint defaults") ||
            !expect(!supports("(fill: bogus)") && !supports("(stroke-linecap: flat)") &&
                        !supports("(stroke-width: 2em)"),
                    "@supports is as strict as the validator")) {
            return 48;
        }

        StyleNode parent_node;
        parent_node.set_tag("view");
        parent_node.set_classes({"parent"});
        StyleNode child_node;
        child_node.set_tag("path");
        child_node.set_classes({"child"});
        child_node.parent = &parent_node;
        parent_node.children().push_back(&child_node);
        StyleNode var_node;
        var_node.set_tag("view");
        var_node.set_classes({"var"});
        const auto sheet = compile_stylesheet(
            ".parent { color: #102030; fill: #ff0000; stroke: none; stroke-width: 2; "
            "stroke-linecap: round; }\n"
            ".child { fill: currentColor; }\n"
            ".var { --ink: #00ff00; fill: var(--ink); stroke: var(--ink); }\n");
        const ComputedStyle parent_style = sheet.compute(parent_node, nullptr);
        const ComputedStyle child_style = sheet.compute(child_node, &parent_style);
        const ComputedStyle var_style = sheet.compute(var_node, nullptr);
        const auto typed_fill = parent_style.typed_color(PropertyId::Fill);
        const auto typed_width = parent_style.effective_typed(PropertyId::StrokeWidth);
        if (!expect(value_is(parent_style, "fill", "rgb(255, 0, 0)") &&
                        value_is(parent_style, "stroke", "none") &&
                        value_is(parent_style, "stroke-width", "2") &&
                        value_is(parent_style, "stroke-linecap", "round") &&
                        value_is(parent_style, "color", "rgb(16, 32, 48)"),
                    "SVG paint properties cascade") ||
            !expect(typed_fill && typed_fill->r == 1.0f && typed_fill->g == 0.0f &&
                        typed_fill->b == 0.0f &&
                        parent_style.typed_keyword(PropertyId::StrokeLinecap) == "round" &&
                        typed_width && typed_width->tag == tessera::ui::style::ValueTag::Number &&
                        typed_width->as_float() == 2.0f,
                    "SVG paint values have typed style forms") ||
            !expect(value_is(child_style, "fill", "currentcolor") &&
                        value_is(child_style, "stroke", "none") &&
                        value_is(child_style, "stroke-width", "2") &&
                        value_is(child_style, "stroke-linecap", "round") &&
                        value_is(child_style, "color", "rgb(16, 32, 48)"),
                    "SVG paint properties inherit and currentColor stays resolvable") ||
            !expect(value_is(var_style, "fill", "rgb(0, 255, 0)") &&
                        value_is(var_style, "stroke", "rgb(0, 255, 0)"),
                    "var() resolves for fill and stroke")) {
            return 49;
        }
    }

    tessera::testing::out() << "property_registry: ok\n";
    return 0;
}
