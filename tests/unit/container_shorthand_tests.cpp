// SPDX-License-Identifier: MIT
//
// The `container` shorthand and `@property` registration parsing (issue #1307): expansion into
// `container-name`/`container-type`, the `@supports` answer, the cascade/container-query effect of
// the shorthand, and which `@property` blocks are kept or refused with a diagnostic.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/supports.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"
#include "tessera/ui/style/var/property_registration.hpp"

#include <map>
#include <string>

namespace {

using tessera::ui::style::Declaration;
using tessera::ui::style::PropertyRegistry;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "container_shorthand: " << message << "\n";
    }
    return condition;
}

std::map<std::string, std::string> expanded(const PropertyRegistry& registry,
                                            const std::string& value, std::size_t* diagnostics) {
    const auto result = registry.expand(Declaration{"container", value, false, 0});
    if (diagnostics != nullptr) {
        *diagnostics = result.diagnostics.size();
    }
    std::map<std::string, std::string> out;
    for (const Declaration& declaration : result.declarations) {
        out[declaration.property] = declaration.value;
    }
    return out;
}

bool shorthand() {
    const PropertyRegistry registry;
    std::size_t diagnostics = 0;
    bool ok = true;

    auto full = expanded(registry, "sidebar / inline-size", &diagnostics);
    ok = expect(full.size() == 2 && full["container-name"] == "sidebar" &&
                    full["container-type"] == "inline-size" && diagnostics == 0,
                "name / type expands to both longhands") &&
         ok;
    auto reset = expanded(registry, "card", &diagnostics);
    ok = expect(reset["container-name"] == "card" && reset["container-type"] == "normal",
                "an omitted type resets container-type to normal") &&
         ok;
    auto multi = expanded(registry, "a b c/size", &diagnostics);
    ok = expect(multi["container-name"] == "a b c" && multi["container-type"] == "size",
                "several names and a tight slash") &&
         ok;
    auto none = expanded(registry, "none / size", &diagnostics);
    ok = expect(none["container-name"] == "none" && none["container-type"] == "size",
                "none is a valid name list") &&
         ok;

    for (const char* bad : {"", "/ size", "name /", "name / wide", "name / size size", "a / b / c",
                            "none a", "and", "1a", "name / size extra"}) {
        ok = expect(expanded(registry, bad, &diagnostics).empty() && diagnostics == 1,
                    std::string("rejected with one diagnostic: '") + bad + "'") &&
             ok;
    }

    const auto important = registry.expand(Declaration{"container", "x / size", true, 7});
    ok = expect(important.declarations.size() == 2 && important.declarations[0].important &&
                    important.declarations[1].offset == 7,
                "important and offset carry to the longhands") &&
         ok;

    const auto condition = tessera::ui::style::parse_supports_condition("(container: x / size)");
    ok =
        expect(condition.ok && tessera::ui::style::evaluate_supports(condition.condition, registry),
               "@supports answers true for container") &&
        ok;
    const auto missing = tessera::ui::style::parse_supports_condition("(container-nope: x)");
    ok = expect(missing.ok && !tessera::ui::style::evaluate_supports(missing.condition, registry),
                "@supports stays false for an unknown name") &&
         ok;
    return ok;
}

bool shorthand_in_sheet() {
    const auto prepared = tessera::ui::style::prepare_stylesheet(
        ".card { container: panel / inline-size; }", PropertyRegistry{});
    bool ok = expect(prepared.items.size() == 1, "one rule");
    if (!ok) {
        return false;
    }
    std::map<std::string, std::string> values;
    for (const auto& declaration : prepared.items[0].declarations) {
        values[declaration.property] = declaration.value;
    }
    return expect(values["container-name"] == "panel" &&
                      values["container-type"] == "inline-size" && prepared.diagnostics.empty(),
                  "the prepared rule carries the expanded longhands");
}

tessera::ui::style::PreparedStyleSheet prepare(const std::string& css) {
    return tessera::ui::style::prepare_stylesheet(css, PropertyRegistry{});
}

bool at_property() {
    bool ok = true;
    const auto good = prepare(
        "@property --gap { syntax: '<length>'; inherits: false; initial-value: 8px; }\n"
        "@property --any { syntax: \"*\"; inherits: true; }\n"
        "@property --mode { syntax: \"light | dark\"; inherits: true; initial-value: dark; }\n"
        "@property --tint { syntax: \"<color>#\"; inherits: false; initial-value: red, #00f; }\n");
    ok = expect(good.diagnostics.empty() && good.property_registrations.size() == 4,
                "four valid registrations, no diagnostics") &&
         ok;
    if (good.property_registrations.size() == 4) {
        const auto& gap = good.property_registrations[0];
        ok = expect(gap.name == "--gap" && gap.syntax == "<length>" && !gap.inherits &&
                        gap.initial_value == "8px" && !gap.universal,
                    "typed registration fields") &&
             ok;
        ok = expect(good.property_registrations[1].universal &&
                        !good.property_registrations[1].has_initial_value,
                    "universal syntax needs no initial-value") &&
             ok;
    }

    const char* bad[] = {
        "@property gap { syntax: '<length>'; inherits: false; initial-value: 8px; }",
        "@property --a { inherits: false; initial-value: 8px; }",
        "@property --a { syntax: '<length>'; initial-value: 8px; }",
        "@property --a { syntax: '<length>'; inherits: maybe; initial-value: 8px; }",
        "@property --a { syntax: '<length>'; inherits: false; }",
        "@property --a { syntax: '<length>'; inherits: false; initial-value: red; }",
        "@property --a { syntax: '<bogus>'; inherits: false; initial-value: 1; }",
        "@property --a { syntax: <length>; inherits: false; initial-value: 1px; }",
        "@property --a;",
    };
    for (const char* css : bad) {
        const auto sheet = prepare(css);
        ok = expect(sheet.property_registrations.empty() && sheet.diagnostics.size() == 1 &&
                        sheet.diagnostics[0].property == "property",
                    std::string("refused with one diagnostic: ") + css) &&
             ok;
    }
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = shorthand() && ok;
    ok = shorthand_in_sheet() && ok;
    ok = at_property() && ok;
    if (!ok) {
        tessera::testing::err() << "container_shorthand: failed\n";
        return 1;
    }
    tessera::testing::out() << "container_shorthand: ok\n";
    return 0;
}
