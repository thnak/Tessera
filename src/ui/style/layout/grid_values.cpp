// SPDX-License-Identifier: MIT
//
// The CSS Grid value grammar shared by the declaration validator, `@supports` and the layout
// engine (docs/specs/grid-v1.md). Keeping one parser here means a value the engine accepts can
// never disagree with what `@supports` reports.

#include "grid_values_internal.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"
#include "tessera/ui/style/query/viewport_units.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::split_top_level;
using tessera::detail::trim;

namespace grid_detail {

bool parse_float(std::string_view text, float& value) {
    const std::string_view token = trim(text);
    if (token.empty()) {
        return false;
    }
    const char* first = token.data();
    const char* last = token.data() + token.size();
    const auto result = std::from_chars(first, last, value, std::chars_format::general);
    return result.ec == std::errc{} && result.ptr == last && std::isfinite(value);
}

// Splits on top-level whitespace, keeping a `repeat(...)`/`minmax(...)` call and a `[line names]`
// group in one token.
std::vector<std::string_view> split_tokens(std::string_view text) {
    std::vector<std::string_view> tokens;
    std::size_t start = std::string_view::npos;
    int depth = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '(' || c == '[') {
            ++depth;
        } else if (c == ')' || c == ']') {
            if (depth > 0) {
                --depth;
            }
        }
        const bool space = std::isspace(static_cast<unsigned char>(c)) != 0;
        if (space && depth == 0) {
            if (start != std::string_view::npos) {
                tokens.push_back(text.substr(start, i - start));
                start = std::string_view::npos;
            }
            continue;
        }
        if (start == std::string_view::npos) {
            start = i;
        }
    }
    if (start != std::string_view::npos) {
        tokens.push_back(text.substr(start));
    }
    return tokens;
}

namespace {

// The enumerator for a viewport size/axis pair (issue #691). `None` means the pair has no grid
// unit, which cannot happen for a pair the shared table produced but keeps the mapping total.
GridLengthUnit grid_unit_for(ViewportSize size, ViewportAxis axis) {
    switch (size) {
    case ViewportSize::Default:
        switch (axis) {
        case ViewportAxis::Width:
            return GridLengthUnit::Vw;
        case ViewportAxis::Height:
            return GridLengthUnit::Vh;
        case ViewportAxis::Min:
            return GridLengthUnit::Vmin;
        case ViewportAxis::Max:
            return GridLengthUnit::Vmax;
        }
        break;
    case ViewportSize::Small:
        switch (axis) {
        case ViewportAxis::Width:
            return GridLengthUnit::Svw;
        case ViewportAxis::Height:
            return GridLengthUnit::Svh;
        case ViewportAxis::Min:
            return GridLengthUnit::Svmin;
        case ViewportAxis::Max:
            return GridLengthUnit::Svmax;
        }
        break;
    case ViewportSize::Large:
        switch (axis) {
        case ViewportAxis::Width:
            return GridLengthUnit::Lvw;
        case ViewportAxis::Height:
            return GridLengthUnit::Lvh;
        case ViewportAxis::Min:
            return GridLengthUnit::Lvmin;
        case ViewportAxis::Max:
            return GridLengthUnit::Lvmax;
        }
        break;
    case ViewportSize::Dynamic:
        switch (axis) {
        case ViewportAxis::Width:
            return GridLengthUnit::Dvw;
        case ViewportAxis::Height:
            return GridLengthUnit::Dvh;
        case ViewportAxis::Min:
            return GridLengthUnit::Dvmin;
        case ViewportAxis::Max:
            return GridLengthUnit::Dvmax;
        }
        break;
    }
    return GridLengthUnit::None;
}

} // namespace

// `<length-percentage>`: the unit set is the stylesheet engine's (px, rem/em, vw, vh, pt, %).
bool parse_length_percentage(std::string_view token, GridTrackSize& out) {
    const std::string_view text = trim(token);
    if (text.empty()) {
        return false;
    }
    if (text.back() == '%') {
        float value = 0.0f;
        if (!parse_float(text.substr(0, text.size() - 1), value) || value < 0.0f) {
            return false;
        }
        out = GridTrackSize{GridTrackKind::Percent, value, GridLengthUnit::None};
        return true;
    }
    std::size_t unit_start = 0;
    while (unit_start < text.size() &&
           (std::isdigit(static_cast<unsigned char>(text[unit_start])) != 0 ||
            text[unit_start] == '.' || text[unit_start] == '+' || text[unit_start] == '-')) {
        ++unit_start;
    }
    const std::string_view unit(text.data() + unit_start, text.size() - unit_start);
    float value = 0.0f;
    if (!parse_float(text.substr(0, unit_start), value) || value < 0.0f) {
        return false;
    }
    GridLengthUnit parsed_unit = GridLengthUnit::None;
    if (unit.empty() || unit == "px") {
        parsed_unit = GridLengthUnit::Px;
    } else if (unit == "rem") {
        parsed_unit = GridLengthUnit::Rem;
    } else if (unit == "em") {
        parsed_unit = GridLengthUnit::Em;
    } else if (unit == "pt") {
        parsed_unit = GridLengthUnit::Pt;
    } else {
        // Every viewport unit comes from the one shared table (issue #691), so a track accepts the
        // same set layout and `@media` do. The table's size/axis pair maps onto the enumerator.
        ViewportSize size = ViewportSize::Default;
        ViewportAxis axis = ViewportAxis::Width;
        if (!parse_viewport_unit(unit, size, axis)) {
            return false;
        }
        parsed_unit = grid_unit_for(size, axis);
        if (parsed_unit == GridLengthUnit::None) {
            return false;
        }
    }
    out = GridTrackSize{GridTrackKind::Fixed, value, parsed_unit};
    return true;
}

namespace {

bool parse_breadth(std::string_view token, bool allow_flex, GridTrackSize& out) {
    const std::string text = lower(trim(token));
    if (text.empty()) {
        return false;
    }
    if (text == "auto") {
        out = GridTrackSize{GridTrackKind::Auto, 0.0f, GridLengthUnit::None};
        return true;
    }
    if (text == "min-content") {
        out = GridTrackSize{GridTrackKind::MinContent, 0.0f, GridLengthUnit::None};
        return true;
    }
    if (text == "max-content") {
        out = GridTrackSize{GridTrackKind::MaxContent, 0.0f, GridLengthUnit::None};
        return true;
    }
    if (text.size() > 2 && text.compare(text.size() - 2, 2, "fr") == 0) {
        if (!allow_flex) {
            return false;
        }
        float value = 0.0f;
        if (!parse_float(std::string_view(text).substr(0, text.size() - 2), value) ||
            value < 0.0f) {
            return false;
        }
        out = GridTrackSize{GridTrackKind::Fr, value, GridLengthUnit::None};
        return true;
    }
    return parse_length_percentage(text, out);
}

} // namespace

bool parse_track(std::string_view token, GridTrack& out) {
    const std::string text = lower(trim(token));
    if (text.empty()) {
        return false;
    }
    if (text.size() > 7 && text.compare(0, 7, "minmax(") == 0 && text.back() == ')') {
        const std::string_view inner(text.data() + 7, text.size() - 8);
        const std::vector<std::string_view> parts = split_top_level(inner, ',');
        if (parts.size() != 2) {
            return false;
        }
        GridTrackSize minimum;
        GridTrackSize maximum;
        if (!parse_breadth(parts[0], false, minimum) || !parse_breadth(parts[1], true, maximum)) {
            return false;
        }
        out = GridTrack{minimum, maximum};
        return true;
    }
    if (text.size() > 13 && text.compare(0, 12, "fit-content(") == 0 && text.back() == ')') {
        // `fit-content(<length-percentage>)` is `minmax(auto, max-content)` clamped to the limit.
        // The limit rides in the max size: a percentage keeps `unit == None`, a length keeps its
        // unit.
        GridTrackSize limit;
        if (!parse_length_percentage(std::string_view(text).substr(12, text.size() - 13), limit)) {
            return false;
        }
        const GridLengthUnit unit =
            limit.kind == GridTrackKind::Percent ? GridLengthUnit::None : limit.unit;
        out = GridTrack{GridTrackSize{GridTrackKind::Auto, 0.0f, GridLengthUnit::None},
                        GridTrackSize{GridTrackKind::FitContent, limit.value, unit}};
        return true;
    }
    GridTrackSize size;
    if (!parse_breadth(text, true, size)) {
        return false;
    }
    if (size.kind == GridTrackKind::Fr) {
        out = GridTrack{GridTrackSize{GridTrackKind::Auto, 0.0f, GridLengthUnit::None}, size};
    } else {
        out = GridTrack{size, size};
    }
    return true;
}

bool is_grid_ident(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    const auto start_ok = [](unsigned char c) {
        return std::isalpha(c) != 0 || c == '_' || c >= 0x80;
    };
    const auto rest_ok = [&](unsigned char c) {
        return start_ok(c) || std::isdigit(c) != 0 || c == '-';
    };
    std::size_t i = 0;
    if (text[0] == '-') {
        // A leading hyphen is allowed only before a name start (or a second hyphen), never a digit.
        i = 1;
        if (text.size() == 1 ||
            (text[1] != '-' && !start_ok(static_cast<unsigned char>(text[1])))) {
            return false;
        }
    } else if (!start_ok(static_cast<unsigned char>(text[0]))) {
        return false;
    }
    for (; i < text.size(); ++i) {
        if (!rest_ok(static_cast<unsigned char>(text[i]))) {
            return false;
        }
    }
    const std::string lowered = lower(text);
    return lowered != "span" && lowered != "auto" && lowered != "none" && lowered != "inherit" &&
           lowered != "initial" && lowered != "unset" && lowered != "default";
}

} // namespace grid_detail

namespace {

bool alignment_keyword(std::string_view value, bool allow_auto) {
    const std::string token = lower(trim(value));
    return token == "start" || token == "end" || token == "center" || token == "stretch" ||
           token == "normal" || token == "left" || token == "right" || token == "flex-start" ||
           token == "flex-end" || token == "legacy" || token == "baseline" ||
           (allow_auto && token == "auto");
}

} // namespace

bool parse_grid_length(std::string_view value, GridTrackSize& out) {
    GridTrackSize size;
    if (!grid_detail::parse_length_percentage(value, size)) {
        return false;
    }
    out = size;
    return true;
}

GridAutoFlow parse_grid_auto_flow(std::string_view value) {
    GridAutoFlow result;
    bool axis_seen = false;
    const std::string text = lower(trim(value));
    for (const std::string_view token : grid_detail::split_tokens(text)) {
        if (token == "row" || token == "column") {
            if (axis_seen) {
                return GridAutoFlow{};
            }
            axis_seen = true;
            result.column = token == "column";
        } else if (token == "dense") {
            if (result.dense) {
                return GridAutoFlow{};
            }
            result.dense = true;
        } else {
            return GridAutoFlow{};
        }
    }
    result.valid = axis_seen || result.dense;
    return result;
}

bool is_supported_grid_auto_flow(std::string_view value) {
    return parse_grid_auto_flow(value).valid;
}

bool is_supported_grid_alignment(std::string_view value) {
    return alignment_keyword(value, /*allow_auto=*/true);
}

bool is_grid_value_property(std::string_view property) {
    return property == "grid-template-columns" || property == "grid-template-rows" ||
           property == "grid-template-areas" || property == "grid-auto-columns" ||
           property == "grid-auto-rows" || property == "grid-column" || property == "grid-row" ||
           property == "grid-auto-flow" || property == "justify-self" ||
           property == "justify-items";
}

bool is_supported_grid_value(std::string_view property, std::string_view value) {
    if (property == "grid-template-columns" || property == "grid-template-rows") {
        return parse_grid_template(value).valid;
    }
    if (property == "grid-template-areas") {
        return parse_grid_areas(value).valid;
    }
    if (property == "grid-auto-columns" || property == "grid-auto-rows") {
        return parse_grid_auto_tracks(value).valid;
    }
    if (property == "grid-column" || property == "grid-row") {
        return parse_grid_line(value).valid;
    }
    if (property == "grid-auto-flow") {
        return is_supported_grid_auto_flow(value);
    }
    return is_supported_grid_alignment(value);
}

const char* grid_value_message(std::string_view property) {
    if (property == "grid-template-columns" || property == "grid-template-rows") {
        return "expected none or a list of track sizes (lengths, percentages, fr, auto, "
               "min-content, max-content, minmax(), fit-content(), repeat(<integer>, ...)) with "
               "optional [line names]; subgrid, masonry and auto-fill/auto-fit are not supported";
    }
    if (property == "grid-template-areas") {
        return "expected none or one quoted string per row; every row needs the same number of "
               "cells, and each named area must be one rectangle";
    }
    if (property == "grid-auto-columns" || property == "grid-auto-rows") {
        return "expected one or more track sizes (lengths, percentages, fr, auto, min-content, "
               "max-content, minmax(), fit-content())";
    }
    if (property == "grid-column" || property == "grid-row") {
        return "expected auto, [<integer>] <name>, <integer>, span [<integer>] [<name>] or "
               "<line> / <line>";
    }
    if (property == "grid-auto-flow") {
        return "grid-auto-flow takes row, column, dense, or one of row or column with dense";
    }
    return "expected one of start, end, center, stretch, normal, left, right, flex-start, "
           "flex-end, auto or legacy";
}

} // namespace tessera::ui::style
