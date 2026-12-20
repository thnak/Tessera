// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <vector>

// Parsed SVG path data (the CSS `d` property, issue #1322). Kept in the foundation layer with its
// own point/command records so the stylesheet aggregate table does not depend on the rendering
// path model; the paint pass converts a value into `rendering::path::PathSegment`s.
namespace tessera::ui::style {

struct PathDataPoint {
    float x = 0.0f;
    float y = 0.0f;

    [[nodiscard]] bool operator==(const PathDataPoint&) const = default;
};

enum class PathDataCommandKind : std::uint8_t {
    move_to = 0,
    line_to = 1,
    quad_to = 2,  // p0 is the control point, p1 the end
    cubic_to = 3, // p0/p1 are the controls, p2 the end
    close = 4,
};

// One absolute command. Relative commands are resolved at parse time and smooth curves (S/T) are
// expanded, so two path values morph exactly when their command kinds and count match (CSS Masking
// 1 section 6.4, the `d` interpolation rule).
struct PathDataCommand {
    PathDataCommandKind kind = PathDataCommandKind::close;
    PathDataPoint p0;
    PathDataPoint p1;
    PathDataPoint p2;

    [[nodiscard]] bool operator==(const PathDataCommand&) const = default;
};

struct PathDataValue {
    std::vector<PathDataCommand> commands;

    [[nodiscard]] bool operator==(const PathDataValue&) const = default;
};

} // namespace tessera::ui::style
