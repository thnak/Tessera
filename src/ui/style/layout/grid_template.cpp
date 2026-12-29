// SPDX-License-Identifier: MIT
//
// The track-list and line grammars of CSS Grid (docs/specs/grid-v1.md): `grid-template-*` with
// `repeat()` and `[line names]`, `grid-auto-columns`/`grid-auto-rows`, and the `grid-column`/
// `grid-row` line values with named lines and `span <name>`. One parser serves the validator,
// `@supports` and the layout engine.

#include "grid_values_internal.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::split_top_level;
using tessera::detail::trim;
using namespace grid_detail;

namespace {

// One element of a template list: a `[names]` group or a track.
struct TemplateItem {
    std::vector<std::string> names;
    GridTrack track;
    bool is_names = false;
};

// Collects tracks and the names of the lines between them. Names written before a track name the
// line that track starts; names after the last track name the final line. Adjacent groups merge.
class TemplateBuilder {
public:
    void add(const TemplateItem& item) {
        if (item.is_names) {
            pending_.insert(pending_.end(), item.names.begin(), item.names.end());
            return;
        }
        result_.line_names.push_back(std::move(pending_));
        pending_.clear();
        result_.tracks.push_back(item.track);
    }

    [[nodiscard]] std::size_t track_count() const {
        return result_.tracks.size();
    }

    // The one `repeat(auto-fill|auto-fit, ...)` of a list; the names written before it name its
    // first line, so they leave the pending group.
    bool set_auto_repeat(bool fit, std::vector<GridTrack> pattern) {
        if (result_.auto_repeat.present) {
            return false;
        }
        result_.auto_repeat = GridAutoRepeat{true, fit, result_.tracks.size(), std::move(pattern),
                                             std::move(pending_)};
        pending_.clear();
        return true;
    }

    GridTemplate finish() {
        if (result_.tracks.empty() && !result_.auto_repeat.present) {
            return GridTemplate{};
        }
        result_.line_names.push_back(std::move(pending_));
        result_.valid = true;
        return std::move(result_);
    }

private:
    GridTemplate result_;
    std::vector<std::string> pending_;
};

bool parse_names(std::string_view token, std::vector<std::string>& names) {
    if (token.size() < 2 || token.front() != '[' || token.back() != ']') {
        return false;
    }
    for (const std::string_view name : split_tokens(token.substr(1, token.size() - 2))) {
        if (!is_grid_ident(name)) {
            return false;
        }
        names.emplace_back(name);
    }
    return true;
}

bool starts_with_repeat(std::string_view token) {
    return token.size() > 8 && lower(token.substr(0, 7)) == "repeat(" && token.back() == ')';
}

bool parse_item(std::string_view token, bool allow_names, TemplateItem& item) {
    if (!token.empty() && token.front() == '[') {
        item.is_names = true;
        return allow_names && parse_names(token, item.names);
    }
    return parse_track(token, item.track);
}

// An auto-repeat pattern track needs a size known without content: a fixed or percentage minimum
// or maximum (CSS Grid 2 section 7.2.3.2), and no line names.
bool auto_repeat_track_ok(const GridTrack& track) {
    const auto definite = [](const GridTrackSize& size) {
        return size.kind == GridTrackKind::Fixed || size.kind == GridTrackKind::Percent;
    };
    return definite(track.min) || definite(track.max);
}

bool parse_auto_repeat(bool fit, std::string_view pattern_text, TemplateBuilder& builder) {
    std::vector<GridTrack> pattern;
    for (const std::string_view token : split_tokens(pattern_text)) {
        TemplateItem item;
        if (!parse_item(token, /*allow_names=*/false, item) || item.is_names ||
            !auto_repeat_track_ok(item.track)) {
            return false;
        }
        pattern.push_back(item.track);
    }
    return !pattern.empty() && pattern.size() <= kMaxTracks &&
           builder.set_auto_repeat(fit, std::move(pattern));
}

bool parse_repeat(std::string_view token, TemplateBuilder& builder) {
    const std::string_view inner(token.data() + 7, token.size() - 8);
    const std::vector<std::string_view> parts = split_top_level(inner, ',');
    if (parts.size() != 2) {
        return false;
    }
    const std::string kind = lower(trim(parts[0]));
    if (kind == "auto-fill" || kind == "auto-fit") {
        return parse_auto_repeat(kind == "auto-fit", parts[1], builder);
    }
    float count = 0.0f;
    if (!parse_float(parts[0], count) || count < 1.0f || count != std::floor(count) ||
        count > static_cast<float>(kMaxTracks)) {
        return false;
    }
    std::vector<TemplateItem> repeated;
    std::size_t repeated_tracks = 0;
    for (const std::string_view inner_token : split_tokens(parts[1])) {
        // `repeat()` cannot nest in CSS; keeping it flat also bounds the expansion.
        if (starts_with_repeat(inner_token)) {
            return false;
        }
        TemplateItem item;
        if (!parse_item(inner_token, /*allow_names=*/true, item)) {
            return false;
        }
        repeated_tracks += item.is_names ? 0 : 1;
        repeated.push_back(std::move(item));
    }
    if (repeated_tracks == 0) {
        return false;
    }
    const auto repeat_count = static_cast<std::size_t>(count);
    if (builder.track_count() + repeated_tracks * repeat_count > kMaxTracks) {
        return false;
    }
    for (std::size_t i = 0; i < repeat_count; ++i) {
        for (const TemplateItem& item : repeated) {
            builder.add(item);
        }
    }
    return true;
}

// One side of a `grid-column`/`grid-row` value: `auto`, `[<integer>] <name>`, `<integer>` or
// `span [<integer>] [<name>]`.
struct LineSide {
    int line = 0;
    int span = 1;
    bool is_span = false;
    std::string name;
};

bool parse_integer(std::string_view token, int& out) {
    float number = 0.0f;
    if (token.empty() || !parse_float(token, number) || number != std::floor(number) ||
        std::abs(number) > static_cast<float>(kMaxLineValue)) {
        return false;
    }
    out = static_cast<int>(number);
    return true;
}

bool parse_line_side(std::string_view text, LineSide& out) {
    const std::vector<std::string_view> tokens = split_tokens(trim(text));
    if (tokens.empty() || tokens.size() > 3) {
        return false;
    }
    if (tokens.size() == 1 && lower(tokens[0]) == "auto") {
        out = LineSide{};
        return true;
    }
    bool is_span = false;
    bool has_int = false;
    int number = 0;
    std::string name;
    for (const std::string_view token : tokens) {
        int parsed = 0;
        if (lower(token) == "span") {
            if (is_span) {
                return false;
            }
            is_span = true;
        } else if (parse_integer(token, parsed)) {
            if (has_int) {
                return false;
            }
            has_int = true;
            number = parsed;
        } else if (is_grid_ident(token) && name.empty()) {
            name = std::string(token);
        } else {
            return false;
        }
    }
    if (is_span) {
        if ((has_int && number < 1) || (!has_int && name.empty())) {
            return false;
        }
        out = LineSide{0, has_int ? number : 1, true, std::move(name)};
        return true;
    }
    if ((has_int && number == 0) || (!has_int && name.empty())) {
        return false;
    }
    out = LineSide{has_int ? number : 0, 1, false, std::move(name)};
    return true;
}

} // namespace

GridTemplate parse_grid_template(std::string_view value) {
    const std::string_view text = trim(value);
    if (text.empty()) {
        return GridTemplate{};
    }
    if (lower(text) == "none") {
        GridTemplate none;
        none.valid = true;
        return none;
    }
    TemplateBuilder builder;
    for (const std::string_view token : split_tokens(text)) {
        if (starts_with_repeat(token)) {
            if (!parse_repeat(token, builder)) {
                return GridTemplate{};
            }
            continue;
        }
        TemplateItem item;
        if (!parse_item(token, /*allow_names=*/true, item) ||
            (!item.is_names && builder.track_count() >= kMaxTracks)) {
            return GridTemplate{};
        }
        builder.add(item);
    }
    return builder.finish();
}

GridTemplate expand_auto_repeat(const GridTemplate& source, std::size_t reps) {
    if (!source.auto_repeat.present) {
        return source;
    }
    const GridAutoRepeat& repeat = source.auto_repeat;
    const std::size_t room =
        kMaxTracks > source.tracks.size() ? kMaxTracks - source.tracks.size() : 0;
    reps = std::min(reps, repeat.pattern.empty() ? std::size_t{0} : room / repeat.pattern.size());
    GridTemplate out;
    out.valid = source.valid;
    out.tracks.reserve(source.tracks.size() + reps * repeat.pattern.size());
    out.tracks.assign(source.tracks.begin(),
                      source.tracks.begin() + static_cast<std::ptrdiff_t>(repeat.index));
    for (std::size_t i = 0; i < reps; ++i) {
        out.tracks.insert(out.tracks.end(), repeat.pattern.begin(), repeat.pattern.end());
    }
    out.tracks.insert(out.tracks.end(),
                      source.tracks.begin() + static_cast<std::ptrdiff_t>(repeat.index),
                      source.tracks.end());
    // Lines: the lines before the repeat, one per repeated track (the first carries the start
    // names), then the lines from the line the repeat ends on.
    const std::size_t inserted = reps * repeat.pattern.size();
    out.line_names.assign(source.line_names.begin(),
                          source.line_names.begin() + static_cast<std::ptrdiff_t>(repeat.index));
    for (std::size_t i = 0; i < inserted; ++i) {
        out.line_names.push_back(i == 0 ? repeat.start_names : std::vector<std::string>{});
    }
    out.line_names.insert(out.line_names.end(),
                          source.line_names.begin() + static_cast<std::ptrdiff_t>(repeat.index),
                          source.line_names.end());
    if (inserted == 0 && !repeat.start_names.empty() && repeat.index < out.line_names.size()) {
        // An empty repeat leaves its start names on the line it sat at.
        auto& at = out.line_names[repeat.index];
        at.insert(at.begin(), repeat.start_names.begin(), repeat.start_names.end());
    }
    out.auto_repeat.fit = repeat.fit;
    out.auto_repeat.index = repeat.index;
    return out;
}

GridTemplate parse_grid_auto_tracks(std::string_view value) {
    const std::vector<std::string_view> tokens = split_tokens(trim(value));
    if (tokens.empty() || tokens.size() > kMaxTracks) {
        return GridTemplate{};
    }
    GridTemplate result;
    for (const std::string_view token : tokens) {
        GridTrack track;
        if (!parse_track(token, track)) {
            return GridTemplate{};
        }
        result.tracks.push_back(track);
    }
    result.valid = true;
    return result;
}

GridLine parse_grid_line(std::string_view value) {
    GridLine result;
    const std::string_view text = trim(value);
    if (text.empty()) {
        return result;
    }
    const std::vector<std::string_view> parts = split_top_level(text, '/');
    if (parts.empty() || parts.size() > 2) {
        return result;
    }
    LineSide start;
    if (!parse_line_side(parts[0], start)) {
        return result;
    }
    LineSide end;
    if (parts.size() == 1) {
        // A lone identifier names both ends (`grid-column: sidebar` is `sidebar / sidebar`).
        if (!start.is_span && start.line == 0 && !start.name.empty()) {
            end.name = start.name;
        }
    } else if (!parse_line_side(parts[1], end)) {
        return result;
    } else if (start.is_span && end.is_span) {
        // `span 2 / span 2`: the end span is dropped (CSS Grid 1 section 8.3).
        end = LineSide{};
    }
    if (start.is_span) {
        // `span 2 / 4` ends at line 4 and starts two tracks earlier.
        result.span = start.span;
        result.span_name = std::move(start.name);
        result.end = end.line;
        result.end_name = std::move(end.name);
    } else if (end.is_span) {
        result.start = start.line;
        result.start_name = std::move(start.name);
        result.span = end.span;
        result.span_name = std::move(end.name);
    } else {
        result.start = start.line;
        result.start_name = std::move(start.name);
        result.end = end.line;
        result.end_name = std::move(end.name);
    }
    result.valid = true;
    return result;
}

} // namespace tessera::ui::style
