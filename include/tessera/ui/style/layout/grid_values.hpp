// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style {

// The supported CSS Grid value grammar (docs/specs/grid-v1.md). One parser serves the declaration
// validator, `@supports` and the layout engine, so all three agree on what V1 accepts. The grammar
// is deliberately small: fixed lengths, percentages, `fr`, `auto`, `min-content`/`max-content`,
// `minmax()` with a non-flexible minimum, `fit-content()`, `repeat(<integer>, ...)`, `[line
// names]`, `grid-template-areas` and `grid-auto-columns`/`grid-auto-rows`.
enum class GridTrackKind : std::uint8_t {
    Fixed,
    Percent,
    Fr,
    Auto,
    MinContent,
    MaxContent,
    // `fit-content(<limit>)` as a track's max size: `value`/`unit` carry the limit, and `unit ==
    // None` means the limit is a percentage. The track's min size is `auto`.
    FitContent,
};

// The length unit a fixed track size carries. `None` means the size is not a length.
enum class GridLengthUnit : std::uint8_t {
    None,
    Px,
    Rem,
    Em,
    Vw,
    Vh,
    Pt,
    // The rest of the viewport family (issue #691). `Vmin`/`Vmax` are the min/max of the two axes;
    // the `S`/`L`/`D` prefixes are the small/large/dynamic viewport, which a desktop window reports
    // as equal to the plain one. Kept as distinct enumerators rather than resolved at parse time
    // because a track size is resolved against the container, not the viewport, at layout time.
    Vmin,
    Vmax,
    Svw,
    Svh,
    Svmin,
    Svmax,
    Lvw,
    Lvh,
    Lvmin,
    Lvmax,
    Dvw,
    Dvh,
    Dvmin,
    Dvmax,
};

struct GridTrackSize {
    GridTrackKind kind = GridTrackKind::Auto;
    float value = 0.0f;
    GridLengthUnit unit = GridLengthUnit::None;
};

// A track is `minmax(min, max)`. A plain track size `X` becomes `minmax(X, X)` for a fixed or
// percentage size and `minmax(auto, X)` otherwise, as in CSS Grid.
struct GridTrack {
    GridTrackSize min;
    GridTrackSize max;
};

// `repeat(auto-fill | auto-fit, <track-list>)` (issue #1305): how many repetitions fit is known
// only once the container's size is, so the parser records the pattern and where it sits and the
// layout engine expands it (`expand_auto_repeat`). Line names inside the pattern are not accepted.
struct GridAutoRepeat {
    bool present = false;
    bool fit = false;      // auto-fit: repetitions no item occupies collapse to nothing
    std::size_t index = 0; // the track index the repetitions are inserted at
    std::vector<GridTrack> pattern;
    std::vector<std::string>
        start_names; // names written before the repeat: the first repeated line
};

struct GridTemplate {
    std::vector<GridTrack> tracks;
    // With an auto-repeat, `tracks`/`line_names` describe the list as if the repeat held no
    // tracks; `expand_auto_repeat` produces the real one.
    GridAutoRepeat auto_repeat;
    // False when the declaration is not in the supported grammar; the caller then treats the
    // container as having no explicit tracks (every track is an implicit `auto` track).
    bool valid = false;
    // The names of each grid line, in line order: `tracks.size() + 1` entries when `valid`
    // (the line before the first track through the line after the last), empty for `none`.
    std::vector<std::vector<std::string>> line_names;
};

// Parses `grid-template-columns`/`grid-template-rows`. `none` is valid and yields no tracks.
[[nodiscard]] GridTemplate parse_grid_template(std::string_view value);

// `reps` repetitions of the auto-repeat pattern inserted at its index, with the line names moved to
// match (the start names on the first repeated line, empty lines inside). `present` is cleared.
// The total is capped at the track limit. A template without an auto-repeat is returned unchanged.
[[nodiscard]] GridTemplate expand_auto_repeat(const GridTemplate& source, std::size_t reps);

// Parses `grid-auto-columns`/`grid-auto-rows`: one or more `<track-size>` values (no `repeat()`,
// no line names, no `none`). The engine cycles the list over the implicit tracks.
[[nodiscard]] GridTemplate parse_grid_auto_tracks(std::string_view value);

// `grid-template-areas`: one rectangle per named area. Lines are 1-based and `*_end` is the line
// after the area, so an area covering the first column has `column_start == 1`, `column_end == 2`.
struct GridArea {
    std::string name;
    int row_start = 1;
    int row_end = 1;
    int column_start = 1;
    int column_end = 1;
};

struct GridAreas {
    std::vector<GridArea> areas;
    int rows = 0;
    int columns = 0;
    bool valid = false;
};

// `none` is valid and yields no areas. A row with a different cell count, or a name whose cells do
// not form one rectangle, makes the whole value invalid.
[[nodiscard]] GridAreas parse_grid_areas(std::string_view value);

// One axis of an item's `grid-column`/`grid-row`. `start`/`end` are 1-based line numbers (a
// negative number counts back from the end of the explicit grid); `0` means `auto`. `span` is used
// when the other side is `auto`.
// A name makes the side a named line: `start_name`/`end_name` is the line name and `start`/`end`
// is the occurrence to count (`0` when none was written, meaning the first, or the area's
// `-start`/`-end` line). `span_name` makes `span` count lines with that name.
struct GridLine {
    int start = 0;
    int end = 0;
    int span = 1;
    bool valid = false;
    std::string start_name;
    std::string end_name;
    std::string span_name;
};

[[nodiscard]] GridLine parse_grid_line(std::string_view value);

// Parses a single `<length-percentage>` token (used for `gap`/`row-gap`/`column-gap`). Returns
// false for `normal`, `auto` and anything outside the supported unit set.
[[nodiscard]] bool parse_grid_length(std::string_view value, GridTrackSize& out);

// `grid-auto-flow`: `row`, `column`, `dense`, `row dense` or `column dense`.
struct GridAutoFlow {
    bool column = false;
    bool dense = false;
    bool valid = false;
};

[[nodiscard]] GridAutoFlow parse_grid_auto_flow(std::string_view value);
[[nodiscard]] bool is_supported_grid_auto_flow(std::string_view value);

// The one validity check the declaration validator and `@supports` share for every grid property
// that has a grammar of its own (the templates, areas, auto tracks, lines, flow and alignment).
[[nodiscard]] bool is_grid_value_property(std::string_view property);
[[nodiscard]] bool is_supported_grid_value(std::string_view property, std::string_view value);
[[nodiscard]] const char* grid_value_message(std::string_view property);

// `justify-items`/`justify-self`/`align-items`/`align-self` keywords V1 understands for grid.
// `baseline` and the `safe`/`unsafe`/`legacy` prefixes are not supported (`legacy` is accepted as
// the registered initial value of `justify-items` and behaves as `normal`).
[[nodiscard]] bool is_supported_grid_alignment(std::string_view value);

} // namespace tessera::ui::style
