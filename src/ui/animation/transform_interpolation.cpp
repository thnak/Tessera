// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/parse_counters.hpp"
#include "transform_interpolation.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

// Runs once per animated property per tick, so parsing keeps everything in fixed-capacity arrays
// of views into the inputs: the one allocation is the returned string (#701).
namespace tessera::ui::animation {
namespace {

constexpr std::size_t kMaxFunctions = 8;
constexpr std::size_t kMaxArgs = 4;

struct Function {
    std::string_view name;
    std::size_t argc = 0;
    std::array<double, kMaxArgs> value{};
    std::array<std::string_view, kMaxArgs> unit{};
};

struct List {
    std::array<Function, kMaxFunctions> functions;
    std::size_t size = 0;
};

bool same_text(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) ==
                      std::tolower(static_cast<unsigned char>(y));
           });
}

bool parse_number(std::string_view text, double& value, std::string_view& unit) {
    tessera::ui::style::count_parse(tessera::ui::style::ParseKind::Number);
    text = tessera::detail::trim(text);
    char token[48];
    if (text.empty() || text.size() >= sizeof(token)) {
        return false;
    }
    std::copy(text.begin(), text.end(), token);
    token[text.size()] = '\0';
    char* end = nullptr;
    value = std::strtod(token, &end);
    if (end == token || !std::isfinite(value)) {
        return false;
    }
    // `unit` views the caller's text: the suffix after the number.
    unit = text.substr(static_cast<std::size_t>(end - token));
    unit = tessera::detail::trim(unit);
    return std::all_of(unit.begin(), unit.end(), [](char c) {
        return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '%';
    });
}

// `none` or a space-separated list of `name(a, b, ...)` with numeric arguments.
bool parse_list(std::string_view text, List& list) {
    text = tessera::detail::trim(text);
    if (text == "none") {
        return true;
    }
    std::size_t index = 0;
    while (index < text.size()) {
        if (std::isspace(static_cast<unsigned char>(text[index])) != 0) {
            ++index;
            continue;
        }
        const std::size_t open = text.find('(', index);
        const std::size_t close = open == std::string_view::npos ? open : text.find(')', open);
        if (open == std::string_view::npos || close == std::string_view::npos ||
            list.size == kMaxFunctions) {
            return false;
        }
        Function& function = list.functions[list.size];
        function.name = tessera::detail::trim(text.substr(index, open - index));
        if (function.name.empty() || same_text(function.name, "matrix") ||
            same_text(function.name, "matrix3d")) {
            return false;
        }
        std::string_view args = text.substr(open + 1, close - open - 1);
        while (true) {
            if (function.argc == kMaxArgs) {
                return false;
            }
            const std::size_t comma = args.find(',');
            if (!parse_number(args.substr(0, comma), function.value[function.argc],
                              function.unit[function.argc])) {
                return false;
            }
            ++function.argc;
            if (comma == std::string_view::npos) {
                break;
            }
            args.remove_prefix(comma + 1);
        }
        ++list.size;
        index = close + 1;
    }
    return true;
}

// Pads the empty `list` with the identity of every function of `like`: `scale` is 1 and every other
// function 0, in the unit of its pair.
void pad_with_identity(List& list, const List& like) {
    for (std::size_t i = 0; i < like.size; ++i) {
        Function identity = like.functions[i];
        const double neutral = like.functions[i].name.size() >= 5 &&
                                       same_text(like.functions[i].name.substr(0, 5), "scale")
                                   ? 1.0
                                   : 0.0;
        identity.value.fill(neutral);
        list.functions[i] = identity;
    }
    list.size = like.size;
}

void append_number(std::string& out, double value) {
    if (std::abs(value) < 0.00005) {
        out += '0';
        return;
    }
    char buffer[64] = {};
    int length = std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    while (length > 0 && buffer[length - 1] == '0') {
        --length;
    }
    if (length > 0 && buffer[length - 1] == '.') {
        --length;
    }
    out.append(buffer, static_cast<std::size_t>(length));
}

} // namespace

bool interpolate_transform_into(std::string& out, std::string_view from, std::string_view to,
                                double t) {
    List lhs;
    List rhs;
    if (!parse_list(from, lhs) || !parse_list(to, rhs)) {
        return false;
    }
    if (lhs.size == 0 && rhs.size > 0) {
        pad_with_identity(lhs, rhs);
    } else if (rhs.size == 0 && lhs.size > 0) {
        pad_with_identity(rhs, lhs);
    }
    if (lhs.size != rhs.size) {
        return false;
    }
    if (lhs.size == 0) {
        out.assign("none");
        return true;
    }

    // Build straight into `out` (its retained buffer is reused): a late shape mismatch returns
    // false with partial text in `out`, which the caller overwrites with its discrete fallback.
    // `out` must not alias `from` or `to`.
    out.clear();
    out.reserve(from.size() + to.size());
    std::string& result = out;
    for (std::size_t i = 0; i < lhs.size; ++i) {
        const Function& a = lhs.functions[i];
        const Function& b = rhs.functions[i];
        if (!same_text(a.name, b.name) || a.argc != b.argc) {
            return false;
        }
        if (i > 0) {
            result += ' ';
        }
        result += a.name;
        result += '(';
        for (std::size_t j = 0; j < a.argc; ++j) {
            // A unitless zero pairs with any unit (`translate(0)` to `translate(10px)`).
            std::string_view unit = a.unit[j];
            if (!same_text(a.unit[j], b.unit[j])) {
                if (a.unit[j].empty() && a.value[j] == 0.0) {
                    unit = b.unit[j];
                } else if (!(b.unit[j].empty() && b.value[j] == 0.0)) {
                    return false;
                }
            }
            if (j > 0) {
                result += ", ";
            }
            append_number(result, a.value[j] + (b.value[j] - a.value[j]) * t);
            result += unit;
        }
        result += ')';
    }
    return true;
}

std::optional<std::string> interpolate_transform(std::string_view from, std::string_view to,
                                                 double t) {
    std::string result;
    if (!interpolate_transform_into(result, from, to, t)) {
        return std::nullopt;
    }
    return result;
}

} // namespace tessera::ui::animation
