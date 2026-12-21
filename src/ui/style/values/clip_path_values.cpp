// SPDX-License-Identifier: MIT
//
// Typed `clip-path` basic-shape parser (ADR-085 slice 7): one grammar implementation shared by
// `prepare`/inline setters (through the aggregate table), the paint adapter and the animation
// interpolator. Shapes keep their lengths unresolved so no consumer re-parses text.

#include "tessera/foundation/value/clip_path_values.hpp"
#include "tessera/foundation/value/value_codec.hpp"
#include "tessera/ui/style/values/clip_path_parse.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace tessera::ui::style {
namespace {

std::string_view trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

// Splits on whitespace at paren depth 0, so `inset(10px 20px)` stays one token while its arguments
// are split later. Commas are dropped, which is what the CSS grammar allows between arguments.
std::vector<std::string> tokenize(std::string_view text) {
    std::vector<std::string> tokens;
    std::string current;
    int depth = 0;
    for (const char character : text) {
        if (character == '(') {
            ++depth;
        } else if (character == ')') {
            --depth;
        }
        if (depth == 0 &&
            (std::isspace(static_cast<unsigned char>(character)) != 0 || character == ',')) {
            if (!current.empty()) {
                tokens.push_back(std::move(current));
                current.clear();
            }
            continue;
        }
        current.push_back(character);
    }
    if (!current.empty()) {
        tokens.push_back(std::move(current));
    }
    return tokens;
}

std::vector<std::string> tokenize_arguments(std::string_view text) {
    std::vector<std::string> tokens;
    std::string current;
    for (const char character : text) {
        if (character == ',' || std::isspace(static_cast<unsigned char>(character)) != 0) {
            if (!current.empty()) {
                tokens.push_back(std::move(current));
                current.clear();
            }
            continue;
        }
        current.push_back(character);
    }
    if (!current.empty()) {
        tokens.push_back(std::move(current));
    }
    return tokens;
}

// One length-percentage: px, a percentage, or a bare zero. Relative units and `calc()` are not
// part of this grammar and stay on the raw text fallback.
bool parse_length(std::string_view token, ClipPathLength& out) {
    if (token.empty()) {
        return false;
    }
    std::string text(token);
    bool percent = false;
    bool px = false;
    if (text.back() == '%') {
        percent = true;
        text.pop_back();
    } else if (text.size() >= 2 && text.compare(text.size() - 2, 2, "px") == 0) {
        text.resize(text.size() - 2);
        px = true;
    }
    if (text.empty()) {
        return false;
    }
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(value)) {
        return false;
    }
    // A bare number is pixels, matching the paint parser's V1 grammar.
    (void)px;
    out.value = static_cast<float>(value);
    out.percent = percent;
    return true;
}

bool split_function(const std::string& token, std::string& name, std::string& arguments) {
    const std::size_t open = token.find('(');
    if (open == std::string::npos || token.back() != ')') {
        return false;
    }
    name = token.substr(0, open);
    arguments = token.substr(open + 1, token.size() - open - 2);
    return true;
}

ClipPathLength expand(const std::vector<ClipPathLength>& list, std::size_t index) {
    switch (list.size()) {
    case 1:
        return list[0];
    case 2:
        return list[index % 2 == 0 ? 0 : 1];
    case 3:
        return index == 0 ? list[0] : (index == 2 ? list[2] : list[1]);
    default:
        return list[index];
    }
}

bool parse_position(const std::vector<std::string>& tokens, std::size_t first, ClipPathLength& x,
                    ClipPathLength& y) {
    x = ClipPathLength{50.0f, true};
    y = ClipPathLength{50.0f, true};
    if (first >= tokens.size()) {
        return true;
    }
    const std::string& token = tokens[first];
    const auto is = [&tokens](std::size_t index, const char* word) {
        return index < tokens.size() && tokens[index] == word;
    };
    if (token == "center") {
        return first + 1 == tokens.size();
    }
    if (token == "left" || token == "right") {
        x = ClipPathLength{token == "left" ? 0.0f : 100.0f, true};
        if (is(first + 1, "top") || is(first + 1, "bottom")) {
            y = ClipPathLength{tokens[first + 1] == "top" ? 0.0f : 100.0f, true};
            return first + 2 == tokens.size();
        }
        return first + 1 == tokens.size();
    }
    if (token == "top" || token == "bottom") {
        y = ClipPathLength{token == "top" ? 0.0f : 100.0f, true};
        if (is(first + 1, "left") || is(first + 1, "right")) {
            x = ClipPathLength{tokens[first + 1] == "left" ? 0.0f : 100.0f, true};
            return first + 2 == tokens.size();
        }
        return first + 1 == tokens.size();
    }
    return parse_length(token, x) && first + 1 < tokens.size() &&
           parse_length(tokens[first + 1], y) && first + 2 == tokens.size();
}

bool parse_inset(const std::string& arguments, ClipPathValue& out) {
    const std::vector<std::string> tokens = tokenize_arguments(arguments);
    if (tokens.empty()) {
        return false;
    }
    std::vector<ClipPathLength> insets;
    std::vector<ClipPathLength> radii;
    bool in_radii = false;
    for (const std::string& token : tokens) {
        if (token == "round") {
            in_radii = true;
            out.rounded = true;
            continue;
        }
        ClipPathLength length;
        if (!parse_length(token, length)) {
            return false;
        }
        (in_radii ? radii : insets).push_back(length);
    }
    if (insets.empty() || insets.size() > 4 || radii.size() > 4 || (in_radii && radii.empty())) {
        return false;
    }
    out.kind = ClipPathValue::Kind::Inset;
    for (std::size_t index = 0; index < 4; ++index) {
        out.lengths[index] = expand(insets, index);
    }
    for (std::size_t index = 0; index < 4; ++index) {
        out.lengths[4 + index] = radii.empty() ? ClipPathLength{} : expand(radii, index);
    }
    return true;
}

bool parse_circle(const std::string& arguments, ClipPathValue& out) {
    const std::vector<std::string> tokens = tokenize_arguments(arguments);
    std::size_t index = 0;
    ClipPathLength radius{50.0f, true};
    if (index < tokens.size() && tokens[index] != "at") {
        if (!parse_length(tokens[index], radius)) {
            return false;
        }
        ++index;
    }
    ClipPathLength x;
    ClipPathLength y;
    if (index < tokens.size()) {
        if (tokens[index] != "at" || !parse_position(tokens, index + 1, x, y)) {
            return false;
        }
    } else {
        x = ClipPathLength{50.0f, true};
        y = ClipPathLength{50.0f, true};
    }
    out.kind = ClipPathValue::Kind::Circle;
    out.lengths[0] = radius;
    out.lengths[1] = x;
    out.lengths[2] = y;
    return true;
}

bool parse_ellipse(const std::string& arguments, ClipPathValue& out) {
    const std::vector<std::string> tokens = tokenize_arguments(arguments);
    ClipPathLength radius_x;
    ClipPathLength radius_y;
    if (tokens.size() < 2 || !parse_length(tokens[0], radius_x) ||
        !parse_length(tokens[1], radius_y)) {
        return false;
    }
    ClipPathLength x;
    ClipPathLength y;
    if (tokens.size() > 2) {
        if (tokens[2] != "at" || !parse_position(tokens, 3, x, y)) {
            return false;
        }
    } else {
        x = ClipPathLength{50.0f, true};
        y = ClipPathLength{50.0f, true};
    }
    out.kind = ClipPathValue::Kind::Ellipse;
    out.lengths[0] = radius_x;
    out.lengths[1] = radius_y;
    out.lengths[2] = x;
    out.lengths[3] = y;
    return true;
}

bool parse_polygon(const std::string& arguments, ClipPathValue& out, bool& overflow) {
    std::vector<std::string> parts;
    std::string current;
    for (const char character : arguments) {
        if (character == ',') {
            parts.push_back(std::move(current));
            current.clear();
            continue;
        }
        current.push_back(character);
    }
    parts.push_back(std::move(current));
    std::size_t first = 0;
    const std::string_view head = trim(parts.front());
    if (head == "nonzero" || head == "evenodd") {
        out.even_odd = head == "evenodd";
        first = 1;
    }
    if (first >= parts.size()) {
        return false;
    }
    std::vector<ClipPathLength> vertices;
    for (std::size_t index = first; index < parts.size(); ++index) {
        const std::vector<std::string> pair = tokenize_arguments(parts[index]);
        ClipPathLength x;
        ClipPathLength y;
        if (pair.size() != 2 || !parse_length(pair[0], x) || !parse_length(pair[1], y)) {
            return false;
        }
        vertices.push_back(x);
        vertices.push_back(y);
    }
    if (vertices.size() > kMaxClipPolygonVertices * 2) {
        // Over the vertex limit a polygon clips to its bounding box (the renderer's rule). The box
        // is computable without the reference box when each axis uses one unit throughout; a
        // polygon mixing px and % on an axis stays unsupported.
        bool uniform = true;
        ClipPathLength min_x = vertices[0];
        ClipPathLength max_x = vertices[0];
        ClipPathLength min_y = vertices[1];
        ClipPathLength max_y = vertices[1];
        for (std::size_t index = 0; index + 1 < vertices.size(); index += 2) {
            const ClipPathLength& x = vertices[index];
            const ClipPathLength& y = vertices[index + 1];
            uniform = uniform && x.percent == min_x.percent && y.percent == min_y.percent;
            min_x.value = std::min(min_x.value, x.value);
            max_x.value = std::max(max_x.value, x.value);
            min_y.value = std::min(min_y.value, y.value);
            max_y.value = std::max(max_y.value, y.value);
        }
        if (!uniform) {
            overflow = true;
            return false;
        }
        vertices = {min_x, min_y, max_x, min_y, max_x, max_y, min_x, max_y};
        out.even_odd = false;
    }
    out.kind = ClipPathValue::Kind::Polygon;
    out.vertex_count = vertices.size();
    for (std::size_t index = 0; index < vertices.size(); ++index) {
        out.polygon[index] = vertices[index].value;
        out.polygon_percent.set(index, vertices[index].percent);
    }
    return true;
}

} // namespace

ClipPathValueResult parse_clip_path_value(std::string_view value) {
    ClipPathValueResult result;
    const std::string_view text = trim(value);
    if (text.empty() || text == "none") {
        return result;
    }
    // `path()` and `url()` are out of scope: reporting them as unsupported rather than as `none`
    // lets a caller count the gap instead of silently painting unclipped.
    if (text.starts_with("path(") || text.starts_with("url(")) {
        result.unsupported = true;
        return result;
    }
    const std::vector<std::string> tokens = tokenize(text);
    if (tokens.size() != 1) {
        result.invalid = true;
        return result;
    }
    std::string name;
    std::string arguments;
    if (!split_function(tokens.front(), name, arguments)) {
        result.invalid = true;
        return result;
    }
    // A nested function (`calc()`, `var()`) is outside this typed grammar; the value stays raw
    // (or is diagnosed as invalid at validation).
    if (arguments.find('(') != std::string::npos && name != "url" && name != "path") {
        result.invalid = true;
        return result;
    }
    bool ok = false;
    bool overflow = false;
    if (name == "inset") {
        ok = parse_inset(arguments, result.value);
    } else if (name == "circle") {
        ok = parse_circle(arguments, result.value);
    } else if (name == "ellipse") {
        ok = parse_ellipse(arguments, result.value);
    } else if (name == "polygon") {
        ok = parse_polygon(arguments, result.value, overflow);
    } else {
        result.unsupported = true;
        return result;
    }
    if (!ok) {
        // An oversized polygon that mixes units on an axis is a value the typed record cannot hold
        // (its bounding box needs the reference box), not a malformed shape: unsupported.
        if (!overflow) {
            result.value = ClipPathValue{};
            result.invalid = true;
        } else {
            result.value = ClipPathValue{};
            result.unsupported = true;
        }
    }
    return result;
}

bool clip_path_value_interpolable(const ClipPathValue& value) noexcept {
    return value.kind != ClipPathValue::Kind::None &&
           (value.kind != ClipPathValue::Kind::Polygon ||
            value.vertex_count <= kMaxClipPolygonVertices);
}

namespace {

[[maybe_unused]] const bool kClipPathTextParserInstalled = [] {
    install_clip_path_text_parser(
        [](std::string_view text) { return parse_clip_path_value(text); });
    return true;
}();

} // namespace

} // namespace tessera::ui::style
