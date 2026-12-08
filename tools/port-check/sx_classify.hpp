// SPDX-License-Identifier: MIT
//
// `tessera sx-classify` (ADR-112, issue #1534): classifies the entries of a MUI-style `sx` object
// into the three things a Tessera port can do with them, so a port author gets a stylesheet class
// and a `style` attribute instead of a rewrite by hand.
//
//   static      a literal value     -> a declaration in the class rule
//   theme       a palette/spacing   -> a declaration that reads a theme token (`var(--color-...)`)
//   dynamic     a state/prop value  -> a custom property in `style={{ "--x": expr }}` plus a
//                                      declaration `prop: var(--x)` (the ADR-112 contract)
//   responsive  `{ xs, md }`        -> the base rule plus `@media (min-width: ...)` rules
//
// Anything else (spread, computed key, an unrecognised callback) is reported as manual work with a
// comment in the output, never dropped silently.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::port_check {

struct SxOptions {
    std::string class_name = "sx"; // the generated class, without the dot
};

struct SxDiagnostic {
    std::string key;
    std::string message;
};

struct SxResult {
    // Empty when the text parsed. Otherwise nothing else in the result is meaningful.
    std::string error;
    std::string stylesheet; // the class rule(s), ready for a .css file
    // The dynamic values, in first-use order: custom property name and the JS expression to put in
    // `style`. Empty for a fully static `sx`.
    std::vector<std::pair<std::string, std::string>> custom_properties;
    // `style={{ "--sx-width": width }}`, empty when there are no dynamic values.
    std::string style_attribute;
    // The theme tokens the stylesheet reads, sorted, so the project can check its theme defines
    // them.
    std::vector<std::string> theme_tokens;
    std::vector<SxDiagnostic> manual; // entries that need hand work
    std::size_t static_count = 0;
    std::size_t theme_count = 0;
    std::size_t dynamic_count = 0;
    std::size_t responsive_count = 0;
};

[[nodiscard]] SxResult classify_sx(std::string_view sx_text, const SxOptions& options = {});

// The report `tessera sx-classify` prints: the stylesheet, the style attribute, the tokens and the
// manual list.
[[nodiscard]] std::string render_sx_text(const SxResult& result);

} // namespace tessera::port_check
