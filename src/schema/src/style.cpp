// SPDX-License-Identifier: MIT

// The style property table (docs/specs/jsx-intrinsics-v1/machine-readable.md section 5). The rows
// are the longhands of src/ui/style/properties/property_registry.cpp (the physical table there plus
// `logical_properties.cpp` and `property_registry_extra.cpp`), grouped by that file's sections so
// the two can be read side by side; the kind decides whether a number in an inline `style` object
// becomes "<n>px" (decision 10 of docs/design/jsx-ir-lowering.md).
//
// The row set is not derivable in code: the schema is a leaf library that must not link or include
// the UI module (machine-readable.md section 4, `schema_layering`), so the registry cannot be
// queried from here. The `schema_style_registry` ctest keeps the two tables equal in both
// directions and checks each kind against the registry's grammar; change both tables together.

#include "tables.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace tessera::schema::internal {
namespace {

constexpr StyleProperty kStyleProperties[] = {
    // Box model: display, sizing, spacing, borders, radii.
    {"display", StyleKind::Keyword, ""},
    {"position", StyleKind::Keyword, ""},
    {"box-sizing", StyleKind::Keyword, ""},
    {"width", StyleKind::Length, ""},
    {"height", StyleKind::Length, ""},
    {"aspect-ratio", StyleKind::Number, "a bare number is a unitless ratio"},
    {"min-width", StyleKind::Length, ""},
    {"min-height", StyleKind::Length, ""},
    {"max-width", StyleKind::Length, ""},
    {"max-height", StyleKind::Length, ""},
    {"top", StyleKind::Length, ""},
    {"right", StyleKind::Length, ""},
    {"bottom", StyleKind::Length, ""},
    {"left", StyleKind::Length, ""},
    // Anchor positioning names (CSS Position 4, #1311): parsed and computed only.
    {"anchor-name", StyleKind::Keyword, "none or comma-separated --dashed idents"},
    {"position-anchor", StyleKind::Keyword, "auto or a --dashed ident"},
    {"margin-top", StyleKind::Length, ""},
    {"margin-right", StyleKind::Length, ""},
    {"margin-bottom", StyleKind::Length, ""},
    {"margin-left", StyleKind::Length, ""},
    {"padding-top", StyleKind::Length, ""},
    {"padding-right", StyleKind::Length, ""},
    {"padding-bottom", StyleKind::Length, ""},
    {"padding-left", StyleKind::Length, ""},
    {"border-top-width", StyleKind::Length, ""},
    {"border-right-width", StyleKind::Length, ""},
    {"border-bottom-width", StyleKind::Length, ""},
    {"border-left-width", StyleKind::Length, ""},
    {"border-top-style", StyleKind::Keyword, ""},
    {"border-right-style", StyleKind::Keyword, ""},
    {"border-bottom-style", StyleKind::Keyword, ""},
    {"border-left-style", StyleKind::Keyword, ""},
    {"border-top-color", StyleKind::Color, ""},
    {"border-right-color", StyleKind::Color, ""},
    {"border-bottom-color", StyleKind::Color, ""},
    {"border-left-color", StyleKind::Color, ""},
    {"border-top-left-radius", StyleKind::Length, ""},
    {"border-top-right-radius", StyleKind::Length, ""},
    {"border-bottom-right-radius", StyleKind::Length, ""},
    {"border-bottom-left-radius", StyleKind::Length, ""},
    {"field-sizing", StyleKind::Keyword, ""},
    {"overflow-x", StyleKind::Keyword, ""},
    {"overflow-y", StyleKind::Keyword, ""},

    // Paint: colors, the shadow list, the two backdrop names and the root-window material.
    {"color", StyleKind::Color, ""},
    {"background-color", StyleKind::Color, ""},
    {"background-image", StyleKind::Keyword,
     "none, a list of gradients, or one url() naming an asset"},
    {"background-clip", StyleKind::Keyword,
     "border-box | text (the background shows inside the glyphs)"},
    {"background-position", StyleKind::Keyword, "per-layer 1 to 4 keyword/px/% values"},
    {"background-repeat", StyleKind::Keyword,
     "per-layer repeat-x | repeat-y | repeat | space | round | no-repeat"},
    {"background-size", StyleKind::Keyword,
     "per-layer auto | cover | contain | <px/%> [<px/%> | auto]"},
    {"mask-image", StyleKind::Keyword, "none or a list of gradients, used as an alpha mask"},
    {"mask-size", StyleKind::Keyword, "per-layer auto | cover | contain | <px/%> [<px/%> | auto]"},
    {"mask-position", StyleKind::Keyword, "per-layer 1 to 4 keyword/px/% values"},
    {"mask-repeat", StyleKind::Keyword,
     "per-layer repeat-x | repeat-y | repeat | space | round | no-repeat"},
    {"mask-mode", StyleKind::Keyword, "per-layer alpha | luminance | match-source"},
    {"mask-origin", StyleKind::Keyword, "per-layer border-box | padding-box | content-box"},
    {"mask-clip", StyleKind::Keyword, "per-layer border-box | padding-box | content-box | no-clip"},
    {"mask-composite", StyleKind::Keyword, "per-layer add | subtract | intersect | exclude"},
    // The `-webkit-mask*` longhands (issue #617): the prefixed spelling a real stylesheet reaches
    // for.
    // Each folds to its canonical name at the registry's expand step, so there is one computed
    // value
    // and the two spellings cannot fight in the cascade (the `-webkit-backdrop-filter` pattern).
    // The
    // `mask` shorthand is not listed for either spelling: this table is the TSX `style` surface,
    // which
    // carries longhands only.
    {"-webkit-mask-image", StyleKind::Keyword, "alias of mask-image"},
    {"-webkit-mask-position", StyleKind::Keyword, "alias of mask-position"},
    {"-webkit-mask-size", StyleKind::Keyword, "alias of mask-size"},
    {"-webkit-mask-repeat", StyleKind::Keyword, "alias of mask-repeat"},
    {"-webkit-mask-mode", StyleKind::Keyword, "alias of mask-mode"},
    {"-webkit-mask-origin", StyleKind::Keyword, "alias of mask-origin"},
    {"-webkit-mask-clip", StyleKind::Keyword, "alias of mask-clip"},
    {"-webkit-background-clip", StyleKind::Keyword, "alias of background-clip"},
    {"-webkit-mask-composite", StyleKind::Keyword, "alias of mask-composite"},
    {"filter", StyleKind::Keyword,
     "none | blur() | drop-shadow() | brightness() | contrast() | grayscale() | sepia() | "
     "saturate() | hue-rotate() | invert() | opacity(), applied to an isolated layer"},
    {"opacity", StyleKind::Number, ""},
    {"mix-blend-mode", StyleKind::Keyword,
     "normal | multiply | screen | overlay | darken | lighten | color-dodge | color-burn | "
     "hard-light | soft-light | difference | exclusion | plus | hue | saturation | color | "
     "luminosity"},
    {"box-shadow", StyleKind::List, "comma-separated shadow list, one per layer"},
    {"text-shadow", StyleKind::List, "comma-separated shadow list, one per layer"},
    // `clip-path` (ADR-068 slice 4, issue #672): a basic-shape function or `none`. `Keyword` is the
    // kind that accepts an arbitrary string, which is what a function value is; the grammar itself
    // is validated by the paint-side parser, not by the schema.
    {"clip-path", StyleKind::Keyword, "none | inset() | circle() | ellipse()"},
    {"backdrop-filter", StyleKind::Keyword, ""},
    {"-webkit-backdrop-filter", StyleKind::Keyword, "alias of backdrop-filter"},
    {"window-backdrop", StyleKind::Keyword, ""},
    // SVG paint on a Path (issue #1883 slice 6): inherited longhands with an empty initial. The
    // schema rows restore the registry/schema parity after the slice added them to the registry.
    {"fill", StyleKind::Color, "colour, none or currentColor on a Path"},
    {"stroke", StyleKind::Color, "colour, none or currentColor on a Path"},
    {"stroke-width", StyleKind::Length, "non-negative px length or bare number"},
    {"stroke-linecap", StyleKind::Keyword, "butt, round or square"},
    // SVG geometry/animation on a Path (issue #1322). `d` is path data, which no small schema kind
    // models, so it takes `Keyword` (the arbitrary-string kind, as `clip-path` does); the grammar
    // is
    // validated by the style parser and the paint side.
    {"d", StyleKind::Keyword, "none or SVG path data (M/L/H/V/C/S/Q/T/Z)"},
    {"stroke-dasharray", StyleKind::List, "none or non-negative px lengths"},
    {"stroke-dashoffset", StyleKind::Length, "px length or bare number"},
    {"z-index", StyleKind::Number, ""},

    // Typography: the font longhands and the text properties.
    {"font-family", StyleKind::List, "comma-separated family list"},
    {"font-size", StyleKind::Length, ""},
    {"font-style", StyleKind::Keyword, ""},
    {"font-weight", StyleKind::Number, "a number stays unitless"},
    {"line-height", StyleKind::Number, "a bare number is a unitless multiplier"},
    {"letter-spacing", StyleKind::Length, ""},
    {"word-spacing", StyleKind::Length, ""},
    {"font-feature-settings", StyleKind::Keyword, "normal or a list of quoted OpenType tags"},
    {"font-variant-ligatures", StyleKind::Keyword, ""},
    {"font-variant-numeric", StyleKind::Keyword, ""},
    {"font-variant-caps", StyleKind::Keyword, ""},
    {"font-variant-east-asian", StyleKind::Keyword, ""},
    {"font-variant-position", StyleKind::Keyword, ""},
    {"font-variant-alternates", StyleKind::Keyword,
     "normal or stylistic()/swash()/styleset() and friends"},
    {"font-kerning", StyleKind::Keyword, "auto, normal or none"},
    {"font-optical-sizing", StyleKind::Keyword, "auto or none"},
    {"font-stretch", StyleKind::Keyword, "normal, a width keyword or a percentage"},
    {"font-synthesis", StyleKind::Keyword, "none or weight, style, small-caps, position"},
    {"font-size-adjust", StyleKind::Keyword, "none, a number or from-font"},
    {"font-variation-settings", StyleKind::Keyword,
     "normal or a list of quoted axis tags with numbers"},
    {"text-align", StyleKind::Keyword, ""},
    {"text-align-last", StyleKind::Keyword, ""},
    {"text-transform", StyleKind::Keyword, ""},
    {"text-overflow", StyleKind::Keyword, ""},
    {"text-indent", StyleKind::Length, "one length; a percentage is not supported"},
    {"text-wrap", StyleKind::Keyword, "wrap, nowrap, balance, pretty or stable"},
    {"line-clamp", StyleKind::Keyword, "none or a positive integer"},
    {"overflow-wrap", StyleKind::Keyword, "initial is break-word, not CSS normal"},
    {"word-break", StyleKind::Keyword, ""},
    {"hyphens", StyleKind::Keyword, "parsed only"},
    {"text-decoration-line", StyleKind::Keyword,
     "none or a set of underline, overline, line-through"},
    {"text-decoration-style", StyleKind::Keyword, "solid only"},
    {"text-decoration-color", StyleKind::Color, ""},
    {"text-decoration-thickness", StyleKind::Length, "auto, from-font or a length"},
    {"text-underline-offset", StyleKind::Length, "auto or a length; a percentage is not supported"},
    {"vertical-align", StyleKind::Length,
     "baseline, sub, super, a length, or on a table cell middle, top, bottom"},
    {"counter-reset", StyleKind::Keyword,
     "none or a list of counter names with an optional integer"},
    {"counter-set", StyleKind::Keyword, "none or a list of counter names with an optional integer"},
    {"counter-increment", StyleKind::Keyword,
     "none or a list of counter names with an optional integer"},
    {"content", StyleKind::Keyword, "normal, none, strings and counter()/counters()"},
    {"list-style-type", StyleKind::Keyword,
     "none, disc, circle, square, decimal, lower/upper-alpha, lower/upper-roman"},
    {"list-style-position", StyleKind::Keyword, "outside or inside"},
    {"list-style-image", StyleKind::Keyword, "none or one url() naming an asset"},
    {"border-collapse", StyleKind::Keyword, "separate or collapse (tables)"},
    {"border-spacing", StyleKind::Length, "one or two lengths (tables)"},
    {"caption-side", StyleKind::Keyword, "top or bottom (tables)"},
    {"table-layout", StyleKind::Keyword, "auto or fixed (tables)"},
    {"white-space", StyleKind::Keyword, ""},
    {"white-space-collapse", StyleKind::Keyword, "collapse or preserve (issue #1252)"},

    // Interaction and layout direction.
    {"visibility", StyleKind::Keyword, ""},
    {"view-transition-name", StyleKind::Keyword, "none or a single CSS identifier (not root)"},
    {"view-transition-fit", StyleKind::Keyword, "auto, fill, cover or contain"},
    {"view-transition-clip", StyleKind::Keyword, "none or common-ancestor"},
    {"cursor", StyleKind::Keyword, ""},
    {"pointer-events", StyleKind::Keyword, ""},
    {"user-select", StyleKind::Keyword, ""},
    // `color-scheme` (issue #620) is what `light-dark()` resolves against: a closed keyword set.
    {"color-scheme", StyleKind::Keyword, ""},
    {"direction", StyleKind::Keyword, ""},
    {"writing-mode", StyleKind::Keyword, ""},

    // Flex: direction, wrap, grow/shrink/basis, justify/align, gap, order.
    {"flex-direction", StyleKind::Keyword, ""},
    {"flex-wrap", StyleKind::Keyword, ""},
    {"flex-grow", StyleKind::Number, ""},
    {"flex-shrink", StyleKind::Number, ""},
    {"flex-basis", StyleKind::Length, ""},
    {"align-items", StyleKind::Keyword, ""},
    {"align-self", StyleKind::Keyword, ""},
    {"align-content", StyleKind::Keyword, ""},
    {"justify-content", StyleKind::Keyword, ""},
    {"justify-items", StyleKind::Keyword, ""},
    {"row-gap", StyleKind::Length, ""},
    {"column-gap", StyleKind::Length, ""},
    {"order", StyleKind::Number, ""},

    // Grid: the track lists and the item placement of docs/specs/grid-v1.md. A track needs a unit
    // or `fr`, and a line is `auto`, `<n>` or `<start> / <end>`, so none of them is a length.
    {"grid-template-columns", StyleKind::List, "track list; a bare number is not a track"},
    {"grid-template-rows", StyleKind::List, "track list; a bare number is not a track"},
    {"grid-column", StyleKind::Keyword, "`<start> / <end>` line value"},
    {"grid-row", StyleKind::Keyword, "`<start> / <end>` line value"},
    {"grid-auto-columns", StyleKind::List, "track sizes; a bare number is not a track"},
    {"grid-auto-flow", StyleKind::Keyword, ""},
    {"grid-auto-rows", StyleKind::List, "track sizes; a bare number is not a track"},
    {"grid-template-areas", StyleKind::Keyword, "one quoted string per row"},
    {"justify-self", StyleKind::Keyword, ""},

    // Scroll: the runtime/style inputs of the scroll controller, and the layout-time anchoring
    // switch (CSS Scroll Anchoring 1, `overflow-anchor`).
    {"scroll-behavior", StyleKind::Keyword, ""},
    {"overflow-anchor", StyleKind::Keyword, ""},
    {"overscroll-behavior", StyleKind::Keyword, ""},
    {"overscroll-effect", StyleKind::Keyword, ""},
    {"scrollbar-gutter", StyleKind::Keyword, ""},
    {"scroll-margin-top", StyleKind::Length, ""},
    {"scroll-margin-right", StyleKind::Length, ""},
    {"scroll-margin-bottom", StyleKind::Length, ""},
    {"scroll-margin-left", StyleKind::Length, ""},
    {"scroll-padding-top", StyleKind::Length, ""},
    {"scroll-padding-right", StyleKind::Length, ""},
    {"scroll-padding-bottom", StyleKind::Length, ""},
    {"scroll-padding-left", StyleKind::Length, ""},
    {"scroll-snap-type", StyleKind::Keyword, ""},
    {"scroll-snap-align", StyleKind::Keyword, ""},
    {"scroll-snap-stop", StyleKind::Keyword, ""},

    // Responsive: the container query inputs.
    {"container-type", StyleKind::Keyword, ""},
    {"container-name", StyleKind::Keyword, ""},
    {"content-visibility", StyleKind::Keyword, ""},
    {"layout-animation", StyleKind::Keyword, "none, position, size or all"},
    {"contain-intrinsic-size", StyleKind::List, "none, or one or two lengths (auto before them)"},

    // Transforms: the function list and its origin (an origin is one or two lengths).
    {"transform", StyleKind::List, "function list; a bare number is not a transform"},
    {"transform-origin", StyleKind::Length, ""},
    {"translate", StyleKind::List, "one or two lengths; a bare number is not a length here"},
    {"rotate", StyleKind::Keyword, "an angle; a bare number must not become `2px`"},
    {"scale", StyleKind::Number, "a unitless factor (one or two values as a string)"},

    // CSS UI 4 / Images 3 / Will Change (issue #1311).
    {"outline-width", StyleKind::Length, ""},
    {"outline-style", StyleKind::Keyword, ""},
    {"outline-color", StyleKind::Color, ""},
    {"outline-offset", StyleKind::Length, ""},
    {"caret-color", StyleKind::Color, ""},
    {"accent-color", StyleKind::Color, ""},
    {"scrollbar-width", StyleKind::Keyword, ""},
    {"scrollbar-color", StyleKind::Keyword, "auto or two colours"},
    {"will-change", StyleKind::List, "a comma-separated property name list"},
    {"interpolate-size", StyleKind::Keyword, "numeric-only or allow-keywords"},
    {"resize", StyleKind::Keyword, ""},
    {"appearance", StyleKind::Keyword, ""},
    {"touch-action", StyleKind::Keyword, "auto, none, manipulation or pan-*/pinch-zoom"},
    {"object-fit", StyleKind::Keyword, ""},
    {"object-position", StyleKind::Keyword, "one to four position keywords or lengths"},

    // Animations and transitions: nine and four longhands plus the two names whose grammar lives
    // in src/ui/animation/ (the registry only accepts them so the cascade stores them).
    {"animation-composition", StyleKind::List, "comma-separated replace, add or accumulate"},
    {"animation-name", StyleKind::Keyword, ""},
    {"animation-duration", StyleKind::Number, "a time; a bare number stays unitless (seconds)"},
    {"animation-timing-function", StyleKind::Keyword, ""},
    {"animation-delay", StyleKind::Number, "a time; a bare number stays unitless (seconds)"},
    {"animation-iteration-count", StyleKind::Number, ""},
    {"animation-direction", StyleKind::Keyword, ""},
    {"animation-fill-mode", StyleKind::Keyword, ""},
    {"animation-play-state", StyleKind::Keyword, ""},
    {"animation-range", StyleKind::List,
     "comma-separated normal or <start> <end>?; the grammar lives in src/ui/animation"},
    {"animation-timeline", StyleKind::List,
     "comma-separated none or scroll() / scroll(x) / scroll(y) or view() / view(x) / view(y) / "
     "view(block) / view(inline); the grammar lives in src/ui/animation"},
    {"animation", StyleKind::Keyword, "shorthand; the grammar lives in src/ui/animation"},
    {"transition-behavior", StyleKind::List, "comma-separated normal or allow-discrete"},
    {"transition-property", StyleKind::List, "comma-separated property names"},
    {"transition-duration", StyleKind::Number, "a time; a bare number stays unitless (seconds)"},
    {"transition-timing-function", StyleKind::Keyword, ""},
    {"transition-delay", StyleKind::Number, "a time; a bare number stays unitless (seconds)"},
    {"transition", StyleKind::Keyword, "shorthand; the grammar lives in src/ui/animation"},

    // Layout direction: the inline-axis logical longhands of stylesheet-v1 section 11.1.
    {"margin-inline-start", StyleKind::Length, ""},
    {"margin-inline-end", StyleKind::Length, ""},
    {"padding-inline-start", StyleKind::Length, ""},
    {"padding-inline-end", StyleKind::Length, ""},
    {"inset-inline-start", StyleKind::Length, ""},
    {"inset-inline-end", StyleKind::Length, ""},
    {"border-inline-start-width", StyleKind::Length, ""},
    {"border-inline-start-style", StyleKind::Keyword, ""},
    {"border-inline-start-color", StyleKind::Color, ""},
    {"border-inline-end-width", StyleKind::Length, ""},
    {"border-inline-end-style", StyleKind::Keyword, ""},
    {"border-inline-end-color", StyleKind::Color, ""},
};

constexpr std::uint64_t style_name_hash(std::string_view name) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const char c : name) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 1099511628211ULL;
    }
    return hash;
}

// Duplicate names are a table bug. The hashes are precomputed so the O(n^2) pass compares integers
// and stays under the compiler's constexpr step limit at ~230 rows; only a hash match compares the
// names themselves.
constexpr bool style_rows_are_valid(std::span<const StyleProperty> list) {
    constexpr std::size_t kMaxRows = 512;
    if (list.size() > kMaxRows) {
        return false;
    }
    std::array<std::uint64_t, kMaxRows> hashes{};
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].name.empty()) {
            return false;
        }
        hashes[i] = style_name_hash(list[i].name);
    }
    for (std::size_t i = 0; i < list.size(); ++i) {
        for (std::size_t j = i + 1; j < list.size(); ++j) {
            if (hashes[i] == hashes[j] && list[i].name == list[j].name) {
                return false;
            }
        }
    }
    return true;
}

// The registry of src/ui/style/properties/property_registry.cpp (the physical table,
// `logical_properties.cpp` and `property_registry_extra.cpp`) lists 143 longhands; the
// `schema_style_registry` test in that module checks that this table and the registry agree name
// for name and kind for grammar.
static_assert(std::size(kStyleProperties) == 236, "the style table has one row per longhand");
static_assert(style_rows_are_valid(kStyleProperties), "style rows are unique and named");

} // namespace

std::span<const StyleProperty> style_property_table() {
    return kStyleProperties;
}

} // namespace tessera::schema::internal
