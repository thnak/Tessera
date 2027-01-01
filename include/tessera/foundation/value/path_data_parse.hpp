// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/path_data_value.hpp"

#include <string_view>

namespace tessera::ui::style {

// The CSS/SVG path-data grammar (SVG 1.1 section 8.3) up to the commands the path model carries:
// M/L/H/V/C/S/Q/T/Z in both absolute and relative forms. `A` (arc) is reported as `unsupported`
// rather than silently flattened, so a morph of two arcs is rejected with a named diagnostic
// instead of an arbitrary curve.
struct PathDataParseResult {
    PathDataValue value;
    bool invalid = false;     // malformed data: a bad command, number or argument count
    bool unsupported = false; // a well-formed command the path model cannot carry (an arc)

    [[nodiscard]] bool ok() const noexcept {
        return !invalid && !unsupported;
    }
};

// Parses `text` into absolute commands. An empty value (`none` is handled by the caller) is
// invalid: a `d` declaration has no empty form.
[[nodiscard]] PathDataParseResult path_data_from_text(std::string_view text);

// The length of the drawn outline in path units, curves measured as 32 chords each and the gaps
// between sub-paths not counted. What `Path pathLength` is scaled against; allocates nothing.
[[nodiscard]] float path_data_length(const PathDataValue& value) noexcept;

} // namespace tessera::ui::style
