// SPDX-License-Identifier: MIT
//
// `@property` registration (stylesheet-v1 section 10, issue #1307). This is the parse and
// validation half: a registration is read from the at-rule block, checked against the CSS
// Properties and Values rules, and stored on the prepared sheet. The compiled sheet then consults
// it for typed computed values, the registered `initial-value` as the `var()` fallback, and
// `inherits: false`. A non-universal registration also types its animations and transitions
// (`interpolate_registered_value` below); a universal (`*`) registration keeps the untyped path.

#pragma once

#include "tessera/ui/style/syntax/parser.hpp"

#include <cstddef>
#include <optional>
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

// Typed animation of a registered custom property (stylesheet-v1 section 10). Interpolates two
// computed values of `registration` at fraction `t` and returns the canonical intermediate value
// the way the computed-value pass would serialize it, or nullopt when CSS makes the pair discrete:
// the values match different components of the syntax (`<length> | <number>`), either value does
// not match the syntax, or the type has no continuous interpolation here (`<custom-ident>`, a
// keyword, a list form, `<image>`/`<url>`/transform functions). A universal (`*`) registration is
// always nullopt: `*` promises no type, so the untyped animation path applies unchanged.
//
// Continuous types: `<number>`, `<integer>` (rounds), `<percentage>`, `<length>`, `<angle>`,
// `<time>`, `<resolution>` when both values use the same unit (a unitless zero takes the other
// side's unit), `<length-percentage>` when both are lengths or both are percentages, and
// `<color>` in the same sRGB machinery as every other colour animation. A relative unit against
// another unit (`10px` to `2em`) is discrete until `calc()` interpolation exists.
[[nodiscard]] std::optional<std::string>
interpolate_registered_value(const PropertyRegistration& registration, std::string_view from,
                             std::string_view to, double t);

// The retained form of `interpolate_registered_value`: the typed value written into `out` in
// place (its buffer is reused, so a caller sampling into a retained declaration allocates
// nothing per sample). Returns false exactly when `interpolate_registered_value` would return
// nullopt, and leaves `out` unchanged then.
bool interpolate_registered_value_into(std::string& out, const PropertyRegistration& registration,
                                       std::string_view from, std::string_view to, double t);

} // namespace tessera::ui::style
