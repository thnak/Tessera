// SPDX-License-Identifier: MIT

#include "svg_geometry.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <system_error>

namespace tessera::compiler::jsx::svg {

std::string format_number(double value) {
    if (value == 0.0) {
        return "0"; // also folds -0
    }
    char buffer[40];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    return std::string(buffer, result.ptr);
}

bool parse_number(std::string_view text, double& out) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\n')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\n')) {
        text.remove_suffix(1);
    }
    if (text.empty()) {
        return false;
    }
    if (text.front() == '+') {
        text.remove_prefix(1);
    }
    const auto result = std::from_chars(text.data(), text.data() + text.size(), out);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() &&
           std::isfinite(out);
}

bool parse_number_list(std::string_view text, std::vector<double>& out) {
    std::size_t at = 0;
    const auto separator = [](char c) { return c == ',' || c == ' ' || c == '\t' || c == '\n'; };
    while (at < text.size()) {
        while (at < text.size() && separator(text[at])) {
            ++at;
        }
        const std::size_t begin = at;
        while (at < text.size() && !separator(text[at])) {
            ++at;
        }
        if (begin == at) {
            break;
        }
        double value = 0.0;
        if (!parse_number(text.substr(begin, at - begin), value)) {
            return false;
        }
        out.push_back(value);
    }
    return true;
}

namespace {

std::string n(double value) {
    return format_number(value);
}

} // namespace

std::string rect_path(double x, double y, double width, double height, double rx, double ry) {
    if (rx <= 0.0 || ry <= 0.0) {
        return "M" + n(x) + " " + n(y) + "H" + n(x + width) + "V" + n(y + height) + "H" + n(x) +
               "Z";
    }
    rx = std::min(rx, width / 2.0);
    ry = std::min(ry, height / 2.0);
    const std::string arc = "A" + n(rx) + " " + n(ry) + " 0 0 1 ";
    return "M" + n(x + rx) + " " + n(y) + "H" + n(x + width - rx) + arc + n(x + width) + " " +
           n(y + ry) + "V" + n(y + height - ry) + arc + n(x + width - rx) + " " + n(y + height) +
           "H" + n(x + rx) + arc + n(x) + " " + n(y + height - ry) + "V" + n(y + ry) + arc +
           n(x + rx) + " " + n(y) + "Z";
}

std::string ellipse_path(double cx, double cy, double rx, double ry) {
    const std::string arc = "A" + n(rx) + " " + n(ry) + " 0 1 0 ";
    return "M" + n(cx - rx) + " " + n(cy) + arc + n(cx + rx) + " " + n(cy) + arc + n(cx - rx) +
           " " + n(cy) + "Z";
}

std::string line_path(double x1, double y1, double x2, double y2) {
    return "M" + n(x1) + " " + n(y1) + "L" + n(x2) + " " + n(y2);
}

std::string poly_path(const std::vector<double>& points, bool closed) {
    std::string out;
    for (std::size_t i = 0; i + 1 < points.size(); i += 2) {
        out += (i == 0 ? "M" : "L") + n(points[i]) + " " + n(points[i + 1]);
    }
    if (closed && !out.empty()) {
        out += "Z";
    }
    return out;
}

} // namespace tessera::compiler::jsx::svg
