// SPDX-License-Identifier: MIT

// CSS Easing Level 2 linear() easing function: parsing and point-list resolution.

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/animation/easing.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::animation {
namespace {

constexpr float kMissing = std::numeric_limits<float>::quiet_NaN();

bool parse_strict_number(std::string_view token, float& value) {
    if (token.empty()) {
        return false;
    }
    for (const char c : token) {
        const bool digit = c >= '0' && c <= '9';
        if (!digit && c != '.' && c != '+' && c != '-' && c != 'e' && c != 'E') {
            return false;
        }
    }
    const std::string text(token);
    char* end = nullptr;
    const float parsed = std::strtof(text.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    value = parsed;
    return true;
}

bool parse_percent(std::string_view token, float& fraction) {
    if (token.size() < 2 || token.back() != '%') {
        return false;
    }
    float percent = 0.0f;
    if (!parse_strict_number(token.substr(0, token.size() - 1), percent)) {
        return false;
    }
    fraction = percent / 100.0f;
    return true;
}

std::vector<std::string_view> split_spaces(std::string_view text) {
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n')) {
            ++i;
        }
        const std::size_t start = i;
        while (i < text.size() && text[i] != ' ' && text[i] != '\t' && text[i] != '\n') {
            ++i;
        }
        if (i > start) {
            out.push_back(text.substr(start, i - start));
        }
    }
    return out;
}

// Fills runs of missing inputs with even spacing between the surrounding known inputs.
void fill_missing_inputs(std::vector<LinearStop>& points) {
    std::size_t i = 0;
    while (i < points.size()) {
        if (!std::isnan(points[i].input)) {
            ++i;
            continue;
        }
        const std::size_t run_start = i;
        while (i < points.size() && std::isnan(points[i].input)) {
            ++i;
        }
        const float before = points[run_start - 1].input;
        const float after = points[i].input;
        const float count = static_cast<float>(i - run_start + 1);
        for (std::size_t k = run_start; k < i; ++k) {
            points[k].input =
                before + (after - before) * static_cast<float>(k - run_start + 1) / count;
        }
    }
}

} // namespace

bool parse_linear_stops(std::string_view arguments, Easing& out) {
    std::vector<LinearStop> points;
    for (const std::string_view part : tessera::detail::split_commas(arguments)) {
        const std::vector<std::string_view> tokens = split_spaces(part);
        if (tokens.empty() || tokens.size() > 3) {
            return false;
        }
        float output = 0.0f;
        if (!parse_strict_number(tokens[0], output)) {
            return false;
        }
        float inputs[2] = {};
        for (std::size_t i = 1; i < tokens.size(); ++i) {
            if (!parse_percent(tokens[i], inputs[i - 1])) {
                return false;
            }
        }
        points.push_back(LinearStop{tokens.size() >= 2 ? inputs[0] : kMissing, output});
        if (tokens.size() == 3) {
            points.push_back(LinearStop{inputs[1], output});
        }
    }
    if (points.size() < 2) {
        return false;
    }

    float largest = -std::numeric_limits<float>::infinity();
    for (const LinearStop& point : points) {
        if (!std::isnan(point.input)) {
            largest = std::max(largest, point.input);
        }
    }
    if (std::isnan(points.front().input)) {
        points.front().input = 0.0f;
    }
    if (std::isnan(points.back().input)) {
        points.back().input = std::max(1.0f, largest);
    }
    float running = -std::numeric_limits<float>::infinity();
    for (LinearStop& point : points) {
        if (!std::isnan(point.input)) {
            point.input = std::max(point.input, running);
            running = point.input;
        }
    }
    fill_missing_inputs(points);

    out = Easing{};
    out.kind = EasingKind::LinearStops;
    out.stops = std::make_shared<const std::vector<LinearStop>>(std::move(points));
    return true;
}

float ease_linear_stops(const std::vector<LinearStop>& stops, float t) {
    if (stops.size() < 2) {
        return t;
    }
    std::size_t a = 0;
    for (std::size_t i = 0; i < stops.size(); ++i) {
        if (stops[i].input <= t) {
            a = i;
        }
    }
    if (a + 1 >= stops.size()) {
        a = stops.size() - 2;
    }
    const LinearStop& from = stops[a];
    const LinearStop& to = stops[a + 1];
    if (from.input == to.input) {
        return to.output;
    }
    const float ratio = (t - from.input) / (to.input - from.input);
    return from.output + ratio * (to.output - from.output);
}

} // namespace tessera::ui::animation
