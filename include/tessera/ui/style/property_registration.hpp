// SPDX-License-Identifier: MIT
//
// `@property` registration (stylesheet-v1 section 10, issue #1307). This is the parse and
// validation half: a registration is read from the at-rule block, checked against the CSS
// Properties and Values rules, and stored on the prepared sheet. Typed computed values, the
// registered `initial-value` as the `var()` fallback, `inherits: false` and animating a registered
// property are Later (V1.1); until then every custom property stays an untyped token stream.

#pragma once

#include "tessera/ui/style/parser.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style {

// One `@property --name { syntax: "..."; inherits: true|false; initial-value: ...; }`.
struct PropertyRegistration {
    std::string name;       // the `--custom-name`, as written
    std::string syntax;     // the quoted syntax string with the quotes removed, e.g. `<length>`
    bool universal = false; // `syntax: "*"`: any token stream, no typing
    bool inherits = false;
    bool has_initial_value = false;
    std::string initial_value;
    std::size_t offset = 0;
};

struct PropertyRegistrationResult {
    bool ok = false;
    PropertyRegistration registration;
    // Why the registration was refused; empty when `ok`.
    std::string error;
};

// Parses and validates one `@property` at-rule. Invalid when: the prelude is not one `--` name; the
// rule has no block; `syntax` or `inherits` is missing or malformed; `syntax` is not `"*"` or a
// sequence of `<data-type>`/keyword components joined by `|` (with `+`/`#` multipliers); a
// non-universal syntax has no `initial-value`; or the `initial-value` does not match the syntax.
// Unknown descriptors are ignored, as in CSS.
[[nodiscard]] PropertyRegistrationResult parse_property_registration(const AtRule& at_rule);

} // namespace tessera::ui::style
