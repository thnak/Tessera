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

// A 2D affine matrix `x' = a*x + c*y + e`, `y' = b*x + d*y + f` (the SVG `matrix` order).
struct Affine {
    double a = 1.0;
    double b = 0.0;
    double c = 0.0;
    double d = 1.0;
    double e = 0.0;
    double f = 0.0;
    [[nodiscard]] bool is_identity() const {
        return a == 1.0 && b == 0.0 && c == 0.0 && d == 1.0 && e == 0.0 && f == 0.0;
    }
};

// Parses an SVG `transform` attribute (`translate`/`scale`/`rotate`/`skewX`/`skewY`/`matrix`,
// composed left to right). False for a malformed list or a function outside that set; the caller
// diagnoses it (issue #1159).
[[nodiscard]] bool parse_transform(std::string_view text, Affine& out);

// `outer * inner`: the inner transform applies first, as SVG list composition does.
[[nodiscard]] Affine compose(const Affine& outer, const Affine& inner);

// Bakes `m` into SVG path data (issue #1159): absolute commands become absolute at the mapped
// points; arcs keep their radii only under a rotation/reflection-free uniform scale and are
// otherwise traced as cubics. Relative commands, shorthand flags and smooth curves are expanded
// to absolute lines/cubic/quadratic/arc segments. Empty result means unparseable input.
[[nodiscard]] std::string bake_transform(std::string_view path_data, const Affine& m);

std::string rect_path(double x, double y, double width, double height, double rx, double ry);
std::string ellipse_path(double cx, double cy, double rx, double ry);
std::string line_path(double x1, double y1, double x2, double y2);
// `points` has an even number of entries (checked by the caller).
std::string poly_path(const std::vector<double>& points, bool closed);

} // namespace tessera::compiler::jsx::svg
