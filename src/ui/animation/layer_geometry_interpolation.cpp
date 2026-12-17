// SPDX-License-Identifier: MIT

#include "layer_geometry_interpolation.hpp"

#include "tessera/detail/text_util.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::animation {
namespace {

using tessera::detail::lower;
using tessera::detail::parse_number;
using tessera::detail::split_commas;
using tessera::detail::trim;

std::vector<std::string_view> tokens_of(std::string_view text) {
    std::vector<std::string_view> tokens;
    std::size_t start = std::string_view::npos;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const bool space = i == text.size() || tessera::detail::is_css_whitespace(text[i]);
        if (!space && start == std::string_view::npos) {
            start = i;
        } else if (space && start != std::string_view::npos) {
            tokens.push_back(text.substr(start, i - start));
            start = std::string_view::npos;
        }
    }
    return tokens;
}

struct LengthToken {
    double value = 0.0;
    std::string unit;
    bool ok = false;
};

LengthToken parse_length_token(std::string_view token) {
    token = trim(token);
    if (token.empty()) {
        return {};
    }
    const unsigned char first = static_cast<unsigned char>(token.front());
    if (!(std::isdigit(first) != 0 || token.front() == '+' || token.front() == '-' ||
          token.front() == '.')) {
        return {};
    }
    double value = 0.0;
    const std::string_view suffix = parse_number(token, value);
    if (suffix.size() == token.size() || !std::isfinite(value)) {
        return {};
    }
    for (const char c : suffix) {
        if (std::isalpha(static_cast<unsigned char>(c)) == 0 && c != '%') {
            return {};
        }
    }
    return LengthToken{value, lower(suffix), true};
}

void format_number_into(std::string& out, double value) {
    if (std::abs(value) < 0.00005) {
        value = 0.0;
    }
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    std::size_t length = std::strlen(buffer);
    while (length > 0 && buffer[length - 1] == '0') {
        --length;
    }
    if (length > 0 && buffer[length - 1] == '.') {
        --length;
    }
    if (length == 0) {
        out.push_back('0');
        return;
    }
    out.append(buffer, length);
}

bool same_keyword(std::string_view lhs, std::string_view rhs) {
    return lower(lhs) == lower(rhs);
}

// One token pair written into `out`; false when the pair is discrete.
bool blend_token(std::string& out, std::string_view from, std::string_view to, double t) {
    if (same_keyword(from, to)) {
        out.append(from);
        return true;
    }
    const LengthToken lhs = parse_length_token(from);
    const LengthToken rhs = parse_length_token(to);
    if (!lhs.ok || !rhs.ok || lhs.unit != rhs.unit) {
        return false;
    }
    format_number_into(out, lhs.value + (rhs.value - lhs.value) * t);
    out.append(lhs.unit);
    return true;
}

} // namespace

bool interpolate_layer_length_list_into(std::string& out, std::string_view from,
                                        std::string_view to, double t) {
    const std::vector<std::string_view> left_groups = split_commas(trim(from));
    const std::vector<std::string_view> right_groups = split_commas(trim(to));
    if (left_groups.empty() || left_groups.size() != right_groups.size()) {
        return false;
    }
    std::string result;
    for (std::size_t group = 0; group < left_groups.size(); ++group) {
        if (left_groups[group].empty() || right_groups[group].empty()) {
            return false;
        }
        const std::vector<std::string_view> left_tokens = tokens_of(left_groups[group]);
        const std::vector<std::string_view> right_tokens = tokens_of(right_groups[group]);
        if (left_tokens.empty() || left_tokens.size() != right_tokens.size()) {
            return false;
        }
        if (group != 0) {
            result += ", ";
        }
        for (std::size_t index = 0; index < left_tokens.size(); ++index) {
            if (index != 0) {
                result.push_back(' ');
            }
            if (!blend_token(result, left_tokens[index], right_tokens[index], t)) {
                return false;
            }
        }
    }
    out = std::move(result);
    return true;
}

} // namespace tessera::ui::animation
