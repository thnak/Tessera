// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Value grammar of `list-style-type` and `list-style-position` (docs/design/list-style.md). One
// definition shared by the registry validator, `@supports`, the `list-style` shorthand and the
// marker painter, so a value the stylesheet accepts is a value the paint pass can draw.
namespace tessera::ui::style {

enum class ListStyleType : std::uint8_t {
    None,
    Disc,
    Circle,
    Square,
    Decimal,
    LowerAlpha,
    UpperAlpha,
    LowerRoman,
    UpperRoman,
};

// `none | disc | circle | square | decimal | lower-alpha | lower-latin | upper-alpha | upper-latin
// | lower-roman | upper-roman`. Every other counter style (`georgian`, `cjk-*`, a quoted string,
// `symbols()`) is not drawable and returns nullopt, so the declaration is dropped with a
// diagnostic.
[[nodiscard]] std::optional<ListStyleType> parse_list_style_type(std::string_view value);

// V1 places the marker outside the item's box, as the UA sheet of every browser does for `ul`/`ol`.
// `inside` would flow the marker into the item's first line, which the layout does not model, so it
// is rejected rather than approximated.
[[nodiscard]] bool is_supported_list_style_position(std::string_view value);

// `list-style-image`: `none` or one `url()` naming an embedded asset (issue #1037,
// docs/design/list-style-image.md). `asset` is the unquoted, trimmed url text, empty for `none`.
// Every other image value (`image-set()`, a gradient, a url with extra tokens, an empty url)
// returns nullopt, so the declaration is dropped with a diagnostic. The case of the path is kept.
struct ListStyleImage {
    std::string asset;
};
[[nodiscard]] std::optional<ListStyleImage> parse_list_style_image(std::string_view value);

// True for the three shape markers (a disc, a ring or a square drawn as geometry, not text).
[[nodiscard]] bool is_bullet_marker(ListStyleType type);

// The counter text of an ordered marker including its suffix, for example `1. `, `b. ` or `iv. `.
// `ordinal` is the counter value (1-based by default; `ol start` can make it zero or negative). A
// value the style cannot spell (alphabetic or roman below 1, roman above 3999) falls back to
// decimal, as CSS does. Empty for `none` and the bullet markers.
[[nodiscard]] std::string list_marker_text(ListStyleType type, std::int32_t ordinal);

// The bare counter text a `counter()`/`counters()` function produces, without the marker's `. `
// suffix (`12`, `b`, `iv`). Same fallbacks as `list_marker_text`; empty for `none` and the bullets.
[[nodiscard]] std::string format_counter_number(ListStyleType type, std::int32_t ordinal);

} // namespace tessera::ui::style
