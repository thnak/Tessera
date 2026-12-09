// SPDX-License-Identifier: MIT
//
// A small reader for the object literal of a MUI-style `sx` prop (ADR-113, issue #1534). It is not
// a JavaScript parser: it understands exactly the shapes an `sx` object takes (identifier, string
// and computed keys, nested objects, spreads, and arbitrary value expressions it keeps as text)
// so `tessera sx-classify` can classify each entry without linking the JSX front end.

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace tessera::port_check {

struct SxEntry {
    std::string key;
    bool key_is_string = false; // quoted key: `'&:hover'`
    bool computed = false;      // `[expr]: value`
    bool spread = false;        // `...expr`; the text is in `value`
    bool is_object = false;     // the value is a nested object, in `children`
    std::string value;          // the value expression, trimmed; empty for a nested object
    std::vector<SxEntry> children;
};

struct SxParse {
    std::vector<SxEntry> entries;
    // The parameter of a leading `(theme) => ({...})`, else `theme`.
    std::string theme_name = "theme";
    // Empty when the text parsed.
    std::string error;
};

// Reads `{ ... }` or `(theme) => ({ ... })`. The depth of nested objects is bounded.
[[nodiscard]] SxParse parse_sx_object(std::string_view text);

} // namespace tessera::port_check
