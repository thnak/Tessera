// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/color/color.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// The `background-image` gradient value (issues #457 and #613).
//
// One gradient layer: `linear-gradient()`, `radial-gradient()` or `conic-gradient()`, each
// optionally prefixed with `repeating-`, with 2 to 8 colour stops (a stop with two positions counts
// as two). Anything else (several layers, `url()`, a colour hint, a relative length such as `em`,
// an `at` position this grammar cannot resolve) is not a value of this grammar and `parse_gradient`
// returns nullopt, so the caller can report it instead of painting a guess.
//
// A stop position is a percentage or a length (CSS Images 4 section 3.5): `red 0 50%` is two stops
// of one colour, `red 10px` sits 10px along the gradient line (linear), along the gradient ray
// (radial, whose length is the horizontal radius), and a conic stop takes an angle or a percentage
// of the turn instead. A px position cannot become a fraction until the box is known, so the value
// keeps it as authored (`StopPositions`) and `resolve_stop_positions` finishes the fix-up at paint
// time. A repeating gradient's period is its last resolved stop minus its first; paint hands that
// ramp to the renderer unexpanded and the fragment shader wraps it, so a 2px period on a 4000px
// line is as cheap as a 200px one.
namespace tessera::ui::style {

// The authored stop count of one gradient (CSS allows any number; this grammar caps it at 8).
inline constexpr std::size_t kMaxGradientStops = 8;
// The cap on an expanded repeating ramp. A ramp shorter than 1/16 of the line/radius is truncated
// here, which is the documented approximation: a browser would keep repeating into the last pixel.
inline constexpr std::size_t kMaxRepeatingStops = 32;

struct GradientStopValue {
    // A fraction of the gradient line (linear), ray (radial) or turn (conic), already fixed up,
    // and not confined to 0..1 (`red -20%, blue 120%` is a ramp wider than the line). While the
    // owning shape's `StopPositions` marks this stop as a length it is px instead.
    float offset = 0.0f;
    ColorRgba color;

    [[nodiscard]] bool operator==(const GradientStopValue&) const = default;
};

// Which stops of a shape still wait for the box. Empty (the common case) means every offset is a
// resolved fraction. Otherwise bit i of `length_mask` says stop i was authored in px (its offset is
// px) and bit i of `auto_mask` says it had no position (its offset is meaningless), because the
// fix-up spreads and clamps positions in one unit and px cannot meet a fraction before the gradient
// line's length is known. Two bytes, so the shapes keep their size (issue #731).
//
// A stop written as `calc(<percentage> +/- <length>)` (#1881) is both: bit i of `length_mask` is
// set, the stop's offset holds the px part, and the pooled entry `mixed_id` names
// (`gradient_mixed.cpp`) says which stops are mixed and holds their percentage parts. A gradient
// without a `calc()` stop has `mixed_id` 0. The id fills the padding the two masks left, so the
// shapes keep their size (#731).
struct StopPositions {
    std::uint8_t length_mask = 0;
    std::uint8_t auto_mask = 0;
    std::uint16_t mixed_id = 0;

    [[nodiscard]] bool pending() const {
        return length_mask != 0;
    }
    friend bool operator==(const StopPositions&, const StopPositions&) = default;
};
static_assert(sizeof(StopPositions) == 4,
              "the side-table id must fit the padding of the two masks");

// CSS convention: 0 points up, 90 right, 180 down (the default).
struct LinearGradientValue {
    float angle_degrees = 180.0f;
    std::array<GradientStopValue, kMaxGradientStops> stops{};
    StopPositions positions;
    std::size_t stop_count = 0;

    [[nodiscard]] bool operator==(const LinearGradientValue&) const = default;
};

// `radial-gradient()` shape. `circle` has one radius; `ellipse` (the default) has two.
enum class RadialShape : std::uint8_t { Circle, Ellipse };

// The size keywords of CSS Images 3 section 3.2.1, plus explicit radii. `Explicit` carries the two
// radii in `RadialGradientValue::radius_x`/`radius_y` (a circle uses `radius_x` only).
enum class RadialSize : std::uint8_t {
    ClosestSide,
    ClosestCorner,
    FarthestSide,
    FarthestCorner,
    Explicit
};

// The gradient's centre as a fraction of the node's border box, so paint resolves it against the
// box it actually paints (the parser has no box). CSS `at 25% 75%` is `{0.25, 0.75}`.
struct RadialPosition {
    float x = 0.5f;
    float y = 0.5f;
    [[nodiscard]] bool operator==(const RadialPosition&) const = default;
};

struct RadialGradientValue {
    RadialShape shape = RadialShape::Ellipse;
    RadialSize size = RadialSize::FarthestCorner;
    // Only meaningful for `RadialSize::Explicit`: the radii in px. A circle uses `radius_x`.
    float radius_x = 0.0f;
    float radius_y = 0.0f;
    RadialPosition position;
    std::array<GradientStopValue, kMaxGradientStops> stops{};
    StopPositions positions;
    std::size_t stop_count = 0;

    [[nodiscard]] bool operator==(const RadialGradientValue&) const = default;
};

// `conic-gradient()` (issue #617). The ramp sweeps clockwise from `from_angle_degrees` around
// `position`, which is a fraction of the node's border box like a radial gradient's centre. CSS
// measures the angle from 12 o'clock (0deg = up, 90deg = right), which is the same convention the
// linear form uses. A stop's offset is a fraction of the full turn, written as an angle
// (`red 90deg`) or a percentage.
struct ConicGradientValue {
    float from_angle_degrees = 0.0f;
    RadialPosition position;
    std::array<GradientStopValue, kMaxGradientStops> stops{};
    StopPositions positions;
    std::size_t stop_count = 0;

    [[nodiscard]] bool operator==(const ConicGradientValue&) const = default;
};

// The tagged union a `background-image` gradient resolves to. `repeating` is carried rather than
// baked into the stops so a caller can tell the two forms apart (diagnostics, tests, a future
// per-pixel path); the stops are the authored ramp either way, and `expand_repeating_stops` is what
// turns a repeating one into a paintable list.
//
// The three shapes share one slot (issue #731). A value is exactly one shape, so carrying all three
// side by side paid for 24 stops where a gradient can use 8: `GradientValue` was 560 bytes and
// `BackgroundLayerList` (8 layers) 4552, which is what `resolve_layers` returned by value once per
// painted node. The union is 200 bytes and the list 1672. `kind` says which member is live, and
// every reader already switches on it.
struct GradientValue {
    enum class Kind : std::uint8_t { Linear, Radial, Conic } kind = Kind::Linear;
    bool repeating = false;
    union {
        LinearGradientValue linear;
        RadialGradientValue radial;
        ConicGradientValue conic;
    };

    GradientValue()
        : linear{} {}
};

// Offsets follow CSS Images 3 section 3.4.3: a missing first/last position is 0/100 %, a missing
// middle one is spread evenly between its neighbours, and a position behind an earlier one is
// raised to it. A list with a px stop keeps its authored positions until
// `resolve_stop_positions` runs the same fix-up in fractions. A corner direction (`to top right`)
// resolves to the diagonal angle of a square box; CSS bends it with the box's aspect ratio, which
// this does not.
//
// `parse_gradient` accepts both shapes and both repeating forms. `parse_linear_gradient` is the
// linear-only entry point kept for callers that only ever want a linear ramp; it returns nullopt
// for a radial value. Both share one grammar implementation.
[[nodiscard]] std::optional<GradientValue> parse_gradient(std::string_view text);
[[nodiscard]] std::optional<LinearGradientValue> parse_linear_gradient(std::string_view text);

// True when `text` starts with a gradient function name this grammar knows (`linear-gradient(`,
// `radial-gradient(`, or either with the `repeating-` prefix), case-insensitively. The `background`
// shorthand uses it to tell a gradient layer from a colour without parsing twice.
[[nodiscard]] bool is_gradient_function(std::string_view text);

// The side table of `calc(<percentage> +/- <length>)` stops (#1881). A gradient names one entry
// through `StopPositions::mixed_id`: the mask of its mixed stops and their percentage parts (0..1
// fractions) by stop index. Entries are interned by content, never freed (a stylesheet's calc
// gradients are few and fixed), and the table is safe to use from any thread. `intern_mixed_stops`
// returns 0 when the table is full (65535 distinct entries), which the parser reports as an
// unsupported gradient.
[[nodiscard]] std::uint16_t
intern_mixed_stops(std::uint8_t mask, const std::array<float, kMaxGradientStops>& fractions);
// True and the percentage part when stop `stop` of entry `id` is a mixed stop.
[[nodiscard]] bool mixed_stop_fraction(std::uint16_t id, std::size_t stop, float& fraction);

// Finishes the stop fix-up for a list that has px or missing positions (`positions.pending()`):
// every px offset becomes `px / line_length_px`, then the CSS Images 4 rules run over the
// fractions (a missing first/last is 0/100 %, a missing middle one is spread evenly, a position
// behind an earlier one is raised to it). Clears `positions`. A no-op for a resolved list. `count`
// is capped at `kMaxGradientStops`; a non-positive length is treated as one pixel.
void resolve_stop_positions(GradientStopValue* stops, std::size_t count, StopPositions& positions,
                            float line_length_px);

// Expands a repeating ramp so it covers the whole [0,1] gradient line/radius: the authored cycle is
// repeated forwards and backwards until it spans 0..1, capped at `kMaxRepeatingStops` entries. The
// paint path no longer uses it (the fragment shader wraps the authored ramp, so there is no cap);
// it stays as the reference for what a repeating ramp means.
// `stops` must have room for `kMaxRepeatingStops` entries and `count` is the authored stop count.
// Returns the expanded count; a ramp with no positive period is returned unchanged. A non-repeating
// gradient never calls this.
[[nodiscard]] std::size_t expand_repeating_stops(GradientStopValue* stops, std::size_t count);

} // namespace tessera::ui::style
