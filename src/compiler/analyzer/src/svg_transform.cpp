// SPDX-License-Identifier: MIT

// SVG `transform` baking for the `<svg>` rewrite (issue #1159): an affine list parses into one
// matrix, and the matrix is applied to path data at compile time so a `Path` leaf never carries
// a transform of its own. Arcs survive only a rotation/reflection-free uniform scale (their
// radii scale with it); every other arc is traced as cubics, which is exact for the ellipse
// segment. Smooth shorthand curves expand against the tracked reflection points.

#include "svg_geometry.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace tessera::compiler::jsx::svg {
namespace {

constexpr double kPi = 3.14159265358979323846;

struct Cursor {
    std::string_view text;
    std::size_t at = 0;

    void skip_separators() {
        while (at < text.size() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\n' ||
                                    text[at] == '\r' || text[at] == ',')) {
            ++at;
        }
    }

    bool number(double& out) {
        skip_separators();
        if (at >= text.size()) {
            return false;
        }
        const char* begin = text.data() + at;
        const char* end = text.data() + text.size();
        const auto result = std::from_chars(begin, end, out);
        if (result.ec != std::errc{} || result.ptr == begin || !std::isfinite(out)) {
            return false;
        }
        at = static_cast<std::size_t>(result.ptr - text.data());
        return true;
    }

    bool done() {
        skip_separators();
        return at >= text.size();
    }
};

bool args(Cursor& cursor, char close, std::vector<double>& out) {
    // Arguments end at the closing paren; each is a plain number.
    while (true) {
        cursor.skip_separators();
        if (cursor.at >= cursor.text.size()) {
            return false;
        }
        if (cursor.text[cursor.at] == close) {
            ++cursor.at;
            return true;
        }
        double value = 0.0;
        if (!cursor.number(value)) {
            return false;
        }
        out.push_back(value);
    }
}

Affine translation(double tx, double ty) {
    return Affine{1.0, 0.0, 0.0, 1.0, tx, ty};
}

Affine scaling(double sx, double sy) {
    return Affine{sx, 0.0, 0.0, sy, 0.0, 0.0};
}

Affine rotation(double degrees) {
    const double radians = degrees * kPi / 180.0;
    const double cos = std::cos(radians);
    const double sin = std::sin(radians);
    return Affine{cos, sin, -sin, cos, 0.0, 0.0};
}

} // namespace

Affine compose(const Affine& outer, const Affine& inner) {
    return Affine{outer.a * inner.a + outer.c * inner.b,
                  outer.b * inner.a + outer.d * inner.b,
                  outer.a * inner.c + outer.c * inner.d,
                  outer.b * inner.c + outer.d * inner.d,
                  outer.a * inner.e + outer.c * inner.f + outer.e,
                  outer.b * inner.e + outer.d * inner.f + outer.f};
}

bool parse_transform(std::string_view text, Affine& out) {
    Cursor cursor{text, 0};
    Affine result;
    bool any = false;
    while (true) {
        cursor.skip_separators();
        if (cursor.at >= text.size()) {
            break;
        }
        const std::size_t name_begin = cursor.at;
        while (cursor.at < text.size() && ((text[cursor.at] >= 'a' && text[cursor.at] <= 'z') ||
                                           (text[cursor.at] >= 'A' && text[cursor.at] <= 'Z'))) {
            ++cursor.at;
        }
        const std::string_view name = text.substr(name_begin, cursor.at - name_begin);
        cursor.skip_separators();
        if (cursor.at >= text.size() || text[cursor.at] != '(') {
            return false;
        }
        ++cursor.at;
        std::vector<double> values;
        if (!args(cursor, ')', values)) {
            return false;
        }
        Affine next;
        if (name == "translate" && (values.size() == 1 || values.size() == 2)) {
            next = translation(values[0], values.size() == 2 ? values[1] : 0.0);
        } else if (name == "scale" && (values.size() == 1 || values.size() == 2)) {
            next = scaling(values[0], values.size() == 2 ? values[1] : values[0]);
        } else if (name == "rotate" && (values.size() == 1 || values.size() == 3)) {
            next = rotation(values[0]);
            if (values.size() == 3) {
                next = compose(translation(values[1], values[2]),
                               compose(next, translation(-values[1], -values[2])));
            }
        } else if (name == "skewX" && values.size() == 1) {
            next = Affine{1.0, 0.0, std::tan(values[0] * kPi / 180.0), 1.0, 0.0, 0.0};
        } else if (name == "skewY" && values.size() == 1) {
            next = Affine{1.0, std::tan(values[0] * kPi / 180.0), 0.0, 1.0, 0.0, 0.0};
        } else if (name == "matrix" && values.size() == 6) {
            next = Affine{values[0], values[1], values[2], values[3], values[4], values[5]};
        } else {
            return false;
        }
        result = compose(result, next);
        any = true;
    }
    if (!any) {
        return false;
    }
    out = result;
    return true;
}

namespace {

struct Point {
    double x = 0.0;
    double y = 0.0;
};

Point map_point(const Affine& m, Point p) {
    return Point{m.a * p.x + m.c * p.y + m.e, m.b * p.x + m.d * p.y + m.f};
}

std::string num(double value) {
    return format_number(value);
}

std::string seg(const char* letter, Point p) {
    return std::string(letter) + num(p.x) + " " + num(p.y);
}

// One ellipse arc as cubics (the endpoint-to-centre conversion of SVG F.6.5), so a transformed
// arc needs no special case: the cubic control points map through the same affine.
std::vector<std::array<Point, 3>> arc_cubics(Point from, double rx, double ry, double rotation,
                                             bool large_arc, bool sweep, Point to) {
    std::vector<std::array<Point, 3>> out;
    const double cos_phi = std::cos(rotation * kPi / 180.0);
    const double sin_phi = std::sin(rotation * kPi / 180.0);
    const double dx = (from.x - to.x) / 2.0;
    const double dy = (from.y - to.y) / 2.0;
    const double x1 = cos_phi * dx + sin_phi * dy;
    const double y1 = -sin_phi * dx + cos_phi * dy;
    rx = std::abs(rx);
    ry = std::abs(ry);
    if (rx == 0.0 || ry == 0.0 || (from.x == to.x && from.y == to.y)) {
        out.push_back({from, from, to});
        return out;
    }
    const double lambda = (x1 * x1) / (rx * rx) + (y1 * y1) / (ry * ry);
    if (lambda > 1.0) {
        const double scale = std::sqrt(lambda);
        rx *= scale;
        ry *= scale;
    }
    const double numerator = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1;
    const double denominator = rx * rx * y1 * y1 + ry * ry * x1 * x1;
    double factor = std::sqrt(std::max(0.0, numerator / denominator));
    if (large_arc == sweep) {
        factor = -factor;
    }
    const double cx1 = factor * rx * y1 / ry;
    const double cy1 = -factor * ry * x1 / rx;
    const double ccx = cos_phi * cx1 - sin_phi * cy1 + (from.x + to.x) / 2.0;
    const double ccy = sin_phi * cx1 + cos_phi * cy1 + (from.y + to.y) / 2.0;
    const double theta_start = std::atan2((from.y - ccy) / ry, (from.x - ccx) / rx);
    const double theta_end = std::atan2((to.y - ccy) / ry, (to.x - ccx) / rx);
    // Angles in the ellipse parameter space; `param` rotates them into place.
    const auto param = [&](double theta) {
        return Point{ccx + rx * std::cos(theta) * cos_phi - ry * std::sin(theta) * sin_phi,
                     ccy + rx * std::cos(theta) * sin_phi + ry * std::sin(theta) * cos_phi};
    };
    double delta = theta_end - theta_start;
    if (!sweep && delta > 0.0) {
        delta -= 2.0 * kPi;
    }
    if (sweep && delta < 0.0) {
        delta += 2.0 * kPi;
    }
    if (!large_arc && std::abs(delta) > kPi) {
        delta += delta > 0.0 ? -2.0 * kPi : 2.0 * kPi;
    }
    if (large_arc && std::abs(delta) < kPi) {
        delta += delta > 0.0 ? 2.0 * kPi : -2.0 * kPi;
    }
    const int pieces = std::max(1, static_cast<int>(std::ceil(std::abs(delta) / (kPi / 2.0))));
    const double step = delta / static_cast<double>(pieces);
    const double kappa = 4.0 / 3.0 * std::tan(step / 4.0);
    for (int i = 0; i < pieces; ++i) {
        const double t0 = theta_start + step * static_cast<double>(i);
        const double t1 = t0 + step;
        const Point p0 = param(t0);
        const Point p3 = param(t1);
        // Derivative of the parametric ellipse at t: (-rx sin t, ry cos t), rotated by phi.
        const auto derivative = [&](double theta) {
            return Point{-rx * std::sin(theta) * cos_phi - ry * std::cos(theta) * sin_phi,
                         -rx * std::sin(theta) * sin_phi + ry * std::cos(theta) * cos_phi};
        };
        const Point d0 = derivative(t0);
        const Point d1 = derivative(t1);
        const Point c1{p0.x + kappa * d0.x, p0.y + kappa * d0.y};
        const Point c2{p3.x - kappa * d1.x, p3.y - kappa * d1.y};
        out.push_back({c1, c2, p3});
    }
    return out;
}

} // namespace

std::string bake_transform(std::string_view path_data, const Affine& m) {
    if (m.is_identity()) {
        return std::string(path_data);
    }
    const bool arc_keeps = m.b == 0.0 && m.c == 0.0 && m.a == m.d && m.a > 0.0;
    Cursor cursor{path_data, 0};
    std::string out;
    Point current;
    Point subpath_start;
    Point reflect_cubic; // control point reflected across `current` for S/T
    Point reflect_quad;
    bool have_reflect_cubic = false;
    bool have_reflect_quad = false;
    char command = 0;
    bool have_current = false;

    const auto read_point = [&](Point& p, bool relative, bool& ok) {
        double x = 0.0;
        double y = 0.0;
        ok = cursor.number(x) && cursor.number(y);
        if (!ok) {
            return;
        }
        p = relative ? Point{current.x + x, current.y + y} : Point{x, y};
    };
    const auto emit_line = [&](Point to) {
        out += seg("L", map_point(m, to));
        // A line breaks the reflection chain (SVG: S/T after a non-curve use the current point).
        have_reflect_cubic = false;
        have_reflect_quad = false;
        current = to;
        have_current = true;
    };
    const auto emit_cubic = [&](Point c1, Point c2, Point to) {
        out += "C" + num(map_point(m, c1).x) + " " + num(map_point(m, c1).y) + " " +
               num(map_point(m, c2).x) + " " + num(map_point(m, c2).y) + " " +
               num(map_point(m, to).x) + " " + num(map_point(m, to).y);
        reflect_cubic = Point{2.0 * to.x - c2.x, 2.0 * to.y - c2.y};
        have_reflect_cubic = true;
        reflect_quad = Point{2.0 * to.x - c2.x, 2.0 * to.y - c2.y};
        have_reflect_quad = true;
        current = to;
        have_current = true;
    };
    const auto emit_quad = [&](Point c, Point to) {
        // A quadratic becomes a cubic with the standard 2/3 control points. The conversion is
        // written inline (not via emit_cubic) so the T reflection stays the quadratic one.
        const Point c1{current.x + (2.0 / 3.0) * (c.x - current.x),
                       current.y + (2.0 / 3.0) * (c.y - current.y)};
        const Point c2{to.x + (2.0 / 3.0) * (c.x - to.x), to.y + (2.0 / 3.0) * (c.y - to.y)};
        out += "C" + num(map_point(m, c1).x) + " " + num(map_point(m, c1).y) + " " +
               num(map_point(m, c2).x) + " " + num(map_point(m, c2).y) + " " +
               num(map_point(m, to).x) + " " + num(map_point(m, to).y);
        reflect_quad = Point{2.0 * to.x - c.x, 2.0 * to.y - c.y};
        have_reflect_quad = true;
        have_reflect_cubic = false;
        current = to;
        have_current = true;
    };

    while (true) {
        cursor.skip_separators();
        if (cursor.at >= path_data.size()) {
            break;
        }
        const char ch = path_data[cursor.at];
        const bool is_letter = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
        if (is_letter) {
            command = ch;
            ++cursor.at;
            if (command == 'Z' || command == 'z') {
                if (!have_current) {
                    return {};
                }
                out += "Z";
                current = subpath_start;
                have_reflect_cubic = false;
                have_reflect_quad = false;
                command = 0;
                continue;
            }
        }
        if (command == 0) {
            return {};
        }
        const bool relative = command >= 'a' && command <= 'z';
        const char upper = relative ? static_cast<char>(command - 'a' + 'A') : command;
        bool ok = true;
        if (upper == 'M' || upper == 'L' || upper == 'T') {
            Point p;
            read_point(p, relative && !(upper == 'M' && !have_current), ok);
            if (!ok) {
                return {};
            }
            // Subsequent coordinate pairs after an M are implicit L.
            if (upper == 'M') {
                out += seg("M", map_point(m, p));
                current = p;
                subpath_start = p;
                have_current = true;
                have_reflect_cubic = false;
                have_reflect_quad = false;
                command = relative ? 'l' : 'L';
            } else if (upper == 'T') {
                const Point c = have_reflect_quad ? reflect_quad : current;
                emit_quad(c, p);
            } else {
                emit_line(p);
            }
        } else if (upper == 'H') {
            double x = 0.0;
            ok = cursor.number(x);
            if (!ok) {
                return {};
            }
            const Point p{relative ? current.x + x : x, current.y};
            emit_line(p);
        } else if (upper == 'V') {
            double y = 0.0;
            ok = cursor.number(y);
            if (!ok) {
                return {};
            }
            const Point p{current.x, relative ? current.y + y : y};
            emit_line(p);
        } else if (upper == 'C' || upper == 'S') {
            Point first;
            Point to;
            read_point(first, relative, ok);
            if (!ok) {
                return {};
            }
            // C reads c1, c2, to; S reads the reflected c1, then c2, to.
            Point c1 = current;
            Point c2 = first;
            if (upper == 'C') {
                c1 = first;
                read_point(c2, relative, ok);
                if (!ok) {
                    return {};
                }
            } else if (have_reflect_cubic) {
                c1 = reflect_cubic;
            }
            read_point(to, relative, ok);
            if (!ok) {
                return {};
            }
            emit_cubic(c1, c2, to);
        } else if (upper == 'Q') {
            Point c;
            Point to;
            read_point(c, relative, ok);
            if (!ok) {
                return {};
            }
            read_point(to, relative, ok);
            if (!ok) {
                return {};
            }
            emit_quad(c, to);
        } else if (upper == 'A') {
            double rx = 0.0;
            double ry = 0.0;
            double rotation = 0.0;
            ok = cursor.number(rx) && cursor.number(ry) && cursor.number(rotation);
            if (!ok) {
                return {};
            }
            cursor.skip_separators();
            bool large_arc = false;
            bool sweep = false;
            const auto flag = [&](bool& value) {
                cursor.skip_separators();
                if (cursor.at >= path_data.size()) {
                    return false;
                }
                const char f = path_data[cursor.at];
                if (f != '0' && f != '1') {
                    return false;
                }
                value = f == '1';
                ++cursor.at;
                return true;
            };
            if (!flag(large_arc) || !flag(sweep)) {
                return {};
            }
            Point to;
            read_point(to, relative, ok);
            if (!ok) {
                return {};
            }
            if (arc_keeps) {
                const Point mapped = map_point(m, to);
                out += "A" + num(rx * m.a) + " " + num(ry * m.a) + " " + num(rotation) + " " +
                       (large_arc ? "1" : "0") + " " + (sweep ? "1" : "0") + " " + num(mapped.x) +
                       " " + num(mapped.y);
                have_reflect_cubic = false;
                have_reflect_quad = false;
                current = to;
                have_current = true;
            } else {
                for (const auto& piece :
                     arc_cubics(current, rx, ry, rotation, large_arc, sweep, to)) {
                    emit_cubic(piece[0], piece[1], piece[2]);
                }
            }
        } else {
            return {};
        }
        if (!ok) {
            return {};
        }
    }
    return out;
}

} // namespace tessera::compiler::jsx::svg
