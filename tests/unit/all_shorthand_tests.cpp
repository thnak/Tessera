// SPDX-License-Identifier: MIT
//
// Issue #1311: the `all` shorthand. It carries only a CSS-wide keyword, fans out to every
// registered longhand except `direction`, leaves custom properties alone, and wins or loses in the
// cascade like the longhands it stands for.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/supports.hpp"

#include <algorithm>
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

} // namespace

int main() {
    const PropertyRegistry registry;
    const auto expand = [&](const std::string& value) {
        return registry.expand(Declaration{"all", value, false, 7});
    };

    const PropertyExpansionResult initial = expand("initial");
    check(initial.diagnostics.empty(), "all: initial is valid");
    std::size_t expected = 0;
    for (const std::string_view name : registry.longhand_names()) {
        expected += name == "direction" || name.starts_with('-') ? 0 : 1;
    }
    check(initial.declarations.size() == expected && expected > 150,
          "one declaration per longhand except direction and the -webkit- aliases");
    const auto has = [&](const std::string& name) {
        return std::any_of(initial.declarations.begin(), initial.declarations.end(),
                           [&](const Declaration& d) { return d.property == name; });
    };
    check(has("color") && has("width") && has("transform") && has("scroll-snap-type"),
          "ordinary longhands are included");
    check(!has("direction"), "direction is excluded");
    check(std::all_of(initial.declarations.begin(), initial.declarations.end(),
                      [](const Declaration& d) {
                          return d.value == "initial" && d.offset == 7 && d.property[0] != '-';
                      }),
          "every declaration is the keyword, keeps the offset, and no custom property is named");

    check(expand("  INHERIT ").declarations.front().value == "inherit", "any case and trimmed");
    for (const char* ok : {"unset", "revert", "revert-layer"}) {
        check(expand(ok).diagnostics.empty(), std::string("all: ") + ok);
    }
    for (const char* bad : {"none", "10px", "", "initial initial", "auto"}) {
        const PropertyExpansionResult result = expand(bad);
        check(result.declarations.empty() && result.diagnostics.size() == 1,
              std::string("all: '") + bad + "' drops the declaration with one diagnostic");
    }
    const PropertyExpansionResult important = registry.expand(Declaration{"all", "unset", true, 0});
    check(important.declarations.front().important, "!important carries to every longhand");

    check(registry.supported("all"), "all is a supported property name");

    // In the cascade: an inherited colour is reset by `all: initial`, a later longhand wins, and a
    // custom property survives.
    ComputedStyle parent;
    parent.set("color", "red");
    parent.set("--token", "1");
    CascadeTable table;
    std::uint64_t order = 1;
    for (const Declaration& d : initial.declarations) {
        table.add(CascadeDeclaration{d.property, d.value, false, Origin::Author, Specificity{},
                                     order++, kUnlayeredLayer});
    }
    table.add(CascadeDeclaration{"width", "10px", false, Origin::Author, Specificity{}, order++,
                                 kUnlayeredLayer});
    const ComputedStyle computed = compute_style(&parent, table);
    check(!computed.contains("color"), "all: initial reset the inherited colour");
    check(computed.find("width") != nullptr && *computed.find("width") == "10px",
          "a later longhand wins over all");
    check(computed.find("--token") != nullptr && *computed.find("--token") == "1",
          "custom properties are not reset");

    const PropertyExpansionResult inherit = expand("inherit");
    CascadeTable inherit_table;
    order = 1;
    for (const Declaration& d : inherit.declarations) {
        inherit_table.add(CascadeDeclaration{d.property, d.value, false, Origin::Author,
                                             Specificity{}, order++, kUnlayeredLayer});
    }
    ComputedStyle width_parent;
    width_parent.set("width", "100px");
    const ComputedStyle inherited = compute_style(&width_parent, inherit_table);
    check(inherited.find("width") != nullptr && *inherited.find("width") == "100px",
          "all: inherit takes a non-inherited property from the parent");

    const SupportsParseResult parsed = parse_supports_condition("(all: initial)");
    check(parsed.ok && evaluate_supports(parsed.condition, registry), "@supports (all: initial)");

    return failures == 0 ? 0 : 1;
}
