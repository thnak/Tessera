// SPDX-License-Identifier: MIT

// Path data of the SVG basic shapes (docs/specs/jsx-intrinsics-v1/html-aliases.md section 5.1,
// issue #545): the rewrite onto `Path` needs every shape as one `d` string, because `Path` is a
// leaf with a single path. Pure functions over numbers, so they are testable without a parser.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::jsx::svg {

// The shortest round-trip spelling of `value` (`12`, `0.5`), with no `-0`.
std::string format_number(double value);

// Parses a plain SVG number (no unit, no percent). False for anything else.
bool parse_number(std::string_view text, double& out);

// A list of numbers separated by commas and/or whitespace (the `points` attribute). False when an
// entry is not a plain number.
bool parse_number_list(std::string_view text, std::vector<double>& out);

std::string rect_path(double x, double y, double width, double height, double rx, double ry);
std::string ellipse_path(double cx, double cy, double rx, double ry);
std::string line_path(double x1, double y1, double x2, double y2);
// `points` has an even number of entries (checked by the caller).
std::string poly_path(const std::vector<double>& points, bool closed);

} // namespace tessera::compiler::jsx::svg
