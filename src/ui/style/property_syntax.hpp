// SPDX-License-Identifier: MIT
//
// The `@property` syntax grammar (stylesheet-v1 sections 9-10): parsing the syntax string,
// matching one value against it, and the canonical form a typed registered custom property
// computes to. One implementation shared by registration-time validation (`initial-value`) and
// computed-value validation/serialization, so the two can never disagree.

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style::detail {

struct SyntaxComponent {
    std::string name; // data type name without `<>`, or a keyword
    bool is_type = false;
    char multiplier = 0; // '+' or '#', 0 for none
};

struct PropertySyntax {
    std::vector<SyntaxComponent> components;
};

// A CSS identifier (`--x` included: two leading hyphens are ident bytes).
[[nodiscard]] bool is_css_ident(std::string_view word);

// Parses `syntax` (never the universal `"*"`, which the caller handles) into its `|`-separated
// components. False when a component is malformed or names an unknown data type.
[[nodiscard]] bool parse_property_syntax(std::string_view syntax, PropertySyntax& out);

// True when `value` is one value of the syntax: any component matches.
[[nodiscard]] bool property_value_matches(const PropertySyntax& syntax, std::string_view value);

// The canonical serialization of `value` for this syntax, or nullopt when it does not match.
// The component that matches (first in syntax order) decides the canonical form: `<length>`
// lower-cases its unit and writes a unitless zero as `0px`, `<number>`/`<integer>` drop a trailing
// fractional part, `<color>` is re-emitted as `rgb()`/`rgba()`, and a multiplier joins its items
// with one space or with `, `.
[[nodiscard]] std::optional<std::string> canonical_property_value(const PropertySyntax& syntax,
                                                                  std::string_view value);

// The first component of `syntax` that `value` matches, or null when none does. Animation needs
// the matching component (not just the canonical text) to tell whether two values are the same
// type and can interpolate: `<length> | <number>` holding `10px` and `2` is a discrete change.
[[nodiscard]] const SyntaxComponent* matching_syntax_component(const PropertySyntax& syntax,
                                                               std::string_view value);

// Canonical serialization of one already-matched component's value. Exposed so typed custom
// property interpolation produces exactly the form the computed-value pass would.
[[nodiscard]] std::optional<std::string> canonical_component_value(const SyntaxComponent& component,
                                                                   std::string_view value);

// The shortest round-tripping decimal form the canonical serializer uses for numbers.
[[nodiscard]] std::string format_syntax_number(double value);

} // namespace tessera::ui::style::detail
