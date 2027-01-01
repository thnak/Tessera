// SPDX-License-Identifier: MIT

#pragma once

#include "paint_frame.hpp"
#include "tessera/foundation/value/backdrop_filter.hpp"
#include "tessera/foundation/value/filter_value.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node_clip.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

// Internal helpers between the paint pass and the style property spellings. Not installed.
namespace tessera::ui::paint::detail {

namespace rhi = tessera::rendering::rhi;

// How one border side is stroked (issue #1885). `solid` also covers every other line style V1
// accepts (`double`, `groove`, `ridge`, `inset`, `outset`), which keep painting as a solid strip;
// `dashed` and `dotted` are split into segments along the edge.
enum class BorderLineStyle : std::uint8_t { Solid, Dashed, Dotted };

// Parses a px or bare-number length. Returns nullopt when the property is missing, uses another
// unit (%, em, ...), or is not a finite number.
std::optional<float> length_value(const style::ComputedStyle& style, style::PropertyRef property);

inline constexpr std::uint8_t kPadLeft = 1;
inline constexpr std::uint8_t kPadRight = 2;
inline constexpr std::uint8_t kPadTop = 4;
inline constexpr std::uint8_t kPadBottom = 8;

// What the paint pass reads from a computed style, parsed once per shared style (the interner folds
// thousands of nodes onto a handful) and kept with the style's storage. Lengths and colours are
// style-pure: the rect-dependent clamps stay with each reader. See ComputedStyle::derived.
struct ParsedPaintStyle {
    rhi::Color current{0.0f, 0.0f, 0.0f, 1.0f};
    float opacity = 1.0f;
    std::optional<rhi::Color> background;
    // Top-left, top-right, bottom-right, bottom-left. Px, or a fraction of the box for a corner
    // whose bit is set in `radius_percent` (resolved against the rect being painted).
    float corner_radii[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    std::uint8_t radius_percent = 0;
    bool radius_supported = true; // false for a unit this pass cannot resolve (`em`, `calc()`)
    float border_top = 0.0f;      // unclamped; see BorderWidths below
    float border_right = 0.0f;
    float border_bottom = 0.0f;
    float border_left = 0.0f;
    std::array<std::optional<rhi::Color>, 4> border_colors; // top, right, bottom, left
    std::array<BorderLineStyle, 4> border_styles{
        BorderLineStyle::Solid, BorderLineStyle::Solid, BorderLineStyle::Solid,
        BorderLineStyle::Solid}; // top, right, bottom, left
    float padding_left = 0.0f;
    float padding_right = 0.0f;
    float padding_top = 0.0f;
    float padding_bottom = 0.0f;
    // Sides whose padding the style alone cannot resolve (`kPadLeft` and friends): paint takes
    // those from the box layout made (`used_padding`, paint_content.hpp).
    std::uint8_t relative_padding = 0;
    bool clips_children = false;
    // Answers to "does this style have one at all", which is the common question per node and was
    // a by-name lookup (delta search, then the registry default) for each of 12 000 nodes. False
    // for a missing value, `none` and an empty list, exactly where the parsers return no shadows.
    bool has_box_shadow = false;
    bool has_text_shadow = false;
    bool has_z_index = false;
    bool has_transform = false;        // `transform`, `translate`, `rotate` or `scale` declared
    bool has_filter = false;           // `filter` declared (any value)
    bool has_backdrop_filter = false;  // `backdrop-filter` or its -webkit- alias declared
    bool has_background_image = false; // `background-image` declared (any value)
    // The declared `mask-image` value, verbatim, so the parse cache can key on the text. Empty
    // when the property is undeclared or its value is empty; whether it paints is a parse,
    // answered by `has_mask_image` (paint_gradient.cpp) through the same cache the
    // `background-image` path uses, not by re-parsing here.
    std::optional<std::string_view> mask_image;
    // True when `mask_image` parses to a non-empty layer list. Filled by whichever path asks
    // first - the derived build below (an uncached parse) or `has_mask_image` through the
    // pass's cache - so the parse is paid once per shared style, never per node per frame.
    bool has_mask_image = false; // `mask-image` parses to at least one non-`none` layer
    // The resolved `mix-blend-mode` (Compositing 1 section 5); `Normal` unless a non-`normal`
    // keyword is declared. Parsed once with the style, like the mask answer above.
    rendering::gpu::LayerBlendMode blend_mode = rendering::gpu::LayerBlendMode::Normal;
    // `background-clip: text`: the background shows only inside the node's own glyphs.
    bool background_clip_text = false;
    // The asset of a `background-image` that is one `url()`, empty otherwise.
    std::string background_url;
    // The asset of a `mask-image` that is one `url()`, empty otherwise.
    std::string mask_url;
    bool border_collapse =
        false;                // `border-collapse: collapse`, the precondition of every table check
    bool has_outline = false; // `outline-style` declared (any value but the initial `none`)
    bool has_clip_path = false; // `clip-path` declared (any value but the initial `none`)
};
const ParsedPaintStyle& parsed_paint_style(const style::ComputedStyle& style);

// The mutable twin of `parsed_paint_style`, for the one caller that resolves a deferred verdict
// (`has_mask_image` through the pass's layer cache) and stores it back, so the other nodes
// sharing this style never re-ask. Falls back to a function-local empty if the style has no
// storage (an empty style holds no `mask-image`, so the answer is false either way).
ParsedPaintStyle& mutable_parsed_paint_style(const style::ComputedStyle& style);

// Clamped to 0..1, default 1 when missing or unparseable.
float opacity_value(const style::ComputedStyle& style);

// Resolves `property` to a color. Missing values and unparseable text return nullopt;
// `currentColor` resolves to `current_color`.
std::optional<rhi::Color> color_value(const style::ComputedStyle& style,
                                      style::PropertyRef property, const rhi::Color& current_color);

// `background-color` resolved against `current_color`; the parsed copy when that is the style's own
// `color`, which is what every paint caller passes.
std::optional<rhi::Color> background_color(const style::ComputedStyle& style,
                                           const rhi::Color& current_color);

// The `color` property; falls back to the CSS initial (black) when missing or invalid.
rhi::Color current_color(const style::ComputedStyle& style);

// Width in px of one border side, or 0 when the side is missing, `none`, `hidden`, or invalid.
float border_width(const style::ComputedStyle& style, style::PropertyRef width_property,
                   style::PropertyRef style_property);

// True when the computed `direction` is `rtl`. The logical inline-side longhands
// (`*-inline-start`/`-end`) resolve to the opposite physical side from the LTR mapping.
bool is_rtl(const style::ComputedStyle& style);

// The four painted border widths for `rect`, clamped against each other so opposing edge strips
// never overlap. A side is 0 unless its style paints it.
struct BorderWidths {
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    float left = 0.0f;
};
BorderWidths border_widths(const style::ComputedStyle& style, const rhi::Rect& rect);

// One border width snapped to whole device pixels (display-aware-rendering.md S3): a visible width
// never rounds below 1 device px, and a fractional device width floors, so a 1 CSS px border at
// scale 1.25 or 1.5 is one crisp row instead of a blurred 1.25 or 1.5. A zero width, or a scale
// that is not finite and positive, is returned unchanged.
float snap_border_width(float width, float device_scale);

// `widths` with each side passed through snap_border_width. Opposing sides cannot overlap because a
// snapped width never exceeds the unsnapped one except when it rises to the 1 device px minimum.
BorderWidths snap_border_widths(const BorderWidths& widths, float device_scale);

// The four painted border colors in top, right, bottom, left order. A declared logical inline-side
// longhand overrides the physical side it maps to for the computed direction, so one stylesheet
// mirrors its borders between LTR and RTL (stylesheet-v1 section 11).
std::array<std::optional<rhi::Color>, 4> border_colors(const style::ComputedStyle& style,
                                                       const rhi::Color& current_color);

// The four border side line styles in top, right, bottom, left order. A declared logical
// inline-side longhand maps to the physical side for the computed direction, exactly like
// border_colors.
std::array<BorderLineStyle, 4> border_line_styles(const style::ComputedStyle& style);

// True when any side is `dashed` or `dotted`: the paint pass splits those sides into edge segments
// instead of emitting one strip (or the rounded ring) per side.
bool has_dashed_or_dotted_border(const style::ComputedStyle& style);

// The padding box (the CSS child clip region): the border box inset by border_widths(style, rect),
// so children cannot paint over the border. Empty when the insets consume the box, so callers skip
// the clip instead of pushing a degenerate one.
std::optional<rhi::Rect> padding_box(const style::ComputedStyle& style, const rhi::Rect& rect);

// The clip a scroll container pushes around its children (the scrollport). When the scene owner set
// `scrollport_insets` (typically to the painted border widths), the clip uses them so clamping,
// painting, and hit testing agree; otherwise it falls back to the style-derived padding box, which
// keeps the default output byte-identical for borderless and bordered containers. Empty when the
// insets consume the box.
std::optional<rhi::Rect> scrollport_clip(const Node& node, const style::ComputedStyle& style,
                                         const rhi::Rect& rect);

// The shared corner radius when all four radii are equal, else nullopt. Missing radii count as 0.
// The one radius every corner of `rect` shares, for the circular primitives. Nullopt when corners
// differ or use an unsupported unit. A percentage on a non-square box is elliptical; the circular
// readers get the smaller axis (see `elliptical_radius` for the exact shape).
std::optional<float> uniform_radius(const style::ComputedStyle& style, const rhi::Rect& rect);

// The horizontal and vertical radius of four equal elliptical corners (`border-radius: 50%` on a
// non-square box), already scaled so opposite corners do not overlap. Nullopt when circular.
struct EllipticalRadius {
    float x = 0.0f;
    float y = 0.0f;
};
std::optional<EllipticalRadius> elliptical_radius(const style::ComputedStyle& style,
                                                  const rhi::Rect& rect);

// The clip that shapes a fill to elliptical corners, mapped into device space. Nullopt for a frame
// a rounded box cannot represent.
std::optional<ShapeClipDraw> elliptical_clip_draw(const EllipticalRadius& radius,
                                                  const rhi::Rect& rect, const Frame& frame);

// True when the element clips its children: `overflow-x` or `overflow-y` is any value other than
// `visible` (hidden/clip/scroll/auto). The paint pass uses one clip rect for both axes.
bool clips_children(const style::ComputedStyle& style);

// Overflow clip for `rect` (the parent's border box) from the four `border-*-radius` properties,
// per-corner and clamped to half the smaller side. A zero-radius result is a rectangular clip.
RoundedClip corner_clip(const style::ComputedStyle& style, const rhi::Rect& rect);

// The node's `clip-path` resolved against `rect` (the border box in sink space, the CSS
// reference box) and mapped through `frame` the way `device_clip` maps the overflow clip.
// Nullopt when the style declares none, the value is `none`/malformed/`url()`/`path()`, or the
// frame cannot represent the shape: the node then paints unclipped (issue #615).
std::optional<ShapeClipDraw> clip_path_draw(const style::ComputedStyle& style,
                                            const rhi::Rect& rect, const Frame& frame);

// The hit-test shape of the same value (issue #615): the parsed basic shape in box-local
// coordinates (origin at the border box's top-left) for `Node::set_clip_shape`. Nullopt when
// the style declares none or the value is none/malformed/unsupported, exactly when paint
// pushes nothing; an over-limit polygon degrades to its bounding box like the renderer.
std::optional<NodeClip> clip_path_shape(const style::ComputedStyle& style, const rhi::Rect& box);

// `font-size` in px (default 16) and `font-weight` (default 400), for painting text runs whose
// PaintData does not override them.
float font_size_value(const style::ComputedStyle& style);
int font_weight_value(const style::ComputedStyle& style);

// The resolved glass filter of a node (glass-v1 section 2), or nullopt when it has none. Reads the
// canonical `backdrop-filter` first and falls back to the `-webkit-` alias, so a style built by
// hand (a test stub, an overlay) behaves like one produced by the cascade. An unparseable value
// resolves to none: the property registry already rejected it, and paint never guesses at a
// half-valid list.
std::optional<style::BackdropFilter> backdrop_filter_value(const style::ComputedStyle& style);

// The computed `filter` (issue #617): nullopt for `none`, a missing value or an unparseable one
// (the registry already dropped those declarations).
std::optional<style::Filter> filter_value(const style::ComputedStyle& style);

} // namespace tessera::ui::paint::detail
