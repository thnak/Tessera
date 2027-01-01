// SPDX-License-Identifier: MIT

#include "paint_properties.hpp"
#include "paint_typed.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/keyword.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/foundation/value/value_codec.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/text/text_readers.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::paint::detail {

using tessera::detail::lower;
using tessera::detail::trim;
namespace {

std::optional<rhi::Color> from_style_color(const style::ColorRgba& color) {
    return rhi::Color{color.r, color.g, color.b, color.a};
}

// A keyword property's text without building the derived text view (ADR-085 slice 7e): the typed
// keyword when the style carries one, else the stored raw/default text (empty for a typed
// non-keyword value).
std::string_view keyword_text(const style::ComputedStyle& style, style::PropertyId id) {
    if (const auto typed = style.effective_typed(id)) {
        if (typed->tag == style::ValueTag::Keyword ||
            typed->tag == style::ValueTag::InlineKeyword) {
            return style.typed_keyword(id);
        }
        return {};
    }
    const style::StyleValue raw = style.find(id);
    return raw != nullptr ? std::string_view(*raw) : std::string_view{};
}

bool paints_border(const style::ComputedStyle& style, style::PropertyId id) {
    const style::Keyword keyword = style.keyword(id);
    return keyword != style::Keyword::Other && keyword != style::Keyword::None &&
           keyword != style::Keyword::Hidden;
}

// Only `dashed` and `dotted` are stroked as segments; every other accepted line style (including a
// missing value) keeps the solid strip it painted before (issue #1885).
BorderLineStyle resolve_line_style(const style::ComputedStyle& style, style::PropertyId id) {
    const style::Keyword keyword = style.keyword(id);
    if (keyword == style::Keyword::Dashed) {
        return BorderLineStyle::Dashed;
    }
    if (keyword == style::Keyword::Dotted) {
        return BorderLineStyle::Dotted;
    }
    return BorderLineStyle::Solid;
}

} // namespace

std::optional<float> length_value(const style::ComputedStyle& style, style::PropertyRef property) {
    return typed_px_length(style, property.id);
}

static float resolve_opacity(const style::ComputedStyle& style) {
    if (const auto typed = typed_number(style, style::PropertyId::Opacity)) {
        return std::clamp(*typed, 0.0f, 1.0f);
    }
    return 1.0f;
}

std::optional<rhi::Color> color_value(const style::ComputedStyle& style,
                                      style::PropertyRef property,
                                      const rhi::Color& current_color) {
    const style::PropertyId id = property.id;
    if (const auto typed = style.typed_color(id)) {
        return from_style_color(*typed);
    }
    if (style.keyword(id) == style::Keyword::Currentcolor) {
        return current_color;
    }
    return std::nullopt;
}

static rhi::Color resolve_current_color(const style::ComputedStyle& style) {
    if (const auto typed = style.typed_color(style::PropertyId::Color)) {
        return from_style_color(*typed).value_or(rhi::Color{0.0f, 0.0f, 0.0f, 1.0f});
    }
    // CSS drops an invalid declaration, so the inherited/initial value (black) applies.
    return rhi::Color{0.0f, 0.0f, 0.0f, 1.0f};
}

float border_width(const style::ComputedStyle& style, style::PropertyRef width_property,
                   style::PropertyRef style_property) {
    if (!paints_border(style, style_property.id)) {
        return 0.0f;
    }
    return typed_px_length(style, width_property.id).value_or(0.0f);
}

bool is_rtl(const style::ComputedStyle& style) {
    return style.keyword(style::PropertyId::Direction) == style::Keyword::Rtl;
}

static std::array<BorderLineStyle, 4>
resolve_border_line_styles(const style::ComputedStyle& style) {
    const bool rtl = is_rtl(style);
    const auto inline_style = [&style](style::PropertyRef logical, style::PropertyRef physical) {
        return resolve_line_style(style, style.contains(logical.id) ? logical.id : physical.id);
    };
    return {resolve_line_style(style, style::PropertyId::BorderTopStyle),
            inline_style(rtl ? style::PropertyId::BorderInlineStartStyle
                             : style::PropertyId::BorderInlineEndStyle,
                         "border-right-style"),
            resolve_line_style(style, style::PropertyId::BorderBottomStyle),
            inline_style(rtl ? style::PropertyId::BorderInlineEndStyle
                             : style::PropertyId::BorderInlineStartStyle,
                         "border-left-style")};
}

static BorderWidths resolve_border_widths(const style::ComputedStyle& style) {
    BorderWidths widths;
    widths.top = border_width(style, "border-top-width", "border-top-style");
    widths.bottom = border_width(style, "border-bottom-width", "border-bottom-style");

    // The inline-start side is the left edge in LTR and the right edge in RTL; a declared logical
    // longhand wins over the physical one it maps to (stylesheet-v1 section 11).
    const bool rtl = is_rtl(style);
    const auto inline_width =
        [&style](style::PropertyRef logical_width, style::PropertyRef logical_style,
                 style::PropertyRef physical_width, style::PropertyRef physical_style) {
            return border_width(
                style, style.contains(logical_width.id) ? logical_width.id : physical_width.id,
                style.contains(logical_style.id) ? logical_style.id : physical_style.id);
        };
    widths.left = inline_width(
        rtl ? style::PropertyId::BorderInlineEndWidth : style::PropertyId::BorderInlineStartWidth,
        rtl ? style::PropertyId::BorderInlineEndStyle : style::PropertyId::BorderInlineStartStyle,
        "border-left-width", "border-left-style");
    widths.right = inline_width(
        rtl ? style::PropertyId::BorderInlineStartWidth : style::PropertyId::BorderInlineEndWidth,
        rtl ? style::PropertyId::BorderInlineStartStyle : style::PropertyId::BorderInlineEndStyle,
        "border-right-width", "border-right-style");
    return widths;
}

BorderWidths border_widths(const style::ComputedStyle& style, const rhi::Rect& rect) {
    const ParsedPaintStyle& parsed = parsed_paint_style(style);
    BorderWidths widths{parsed.border_top, parsed.border_right, parsed.border_bottom,
                        parsed.border_left};
    widths.top = std::min(widths.top, rect.height);
    widths.bottom = std::min(widths.bottom, rect.height - widths.top);
    widths.left = std::min(widths.left, rect.width);
    widths.right = std::min(widths.right, rect.width - widths.left);
    return widths;
}

float snap_border_width(float width, float device_scale) {
    if (!(width > 0.0f) || !std::isfinite(width) || !(device_scale > 0.0f) ||
        !std::isfinite(device_scale)) {
        return width;
    }
    // The epsilon keeps 1.0 * 1.25 * (1 / 1.25) style round trips from flooring one row short.
    const float device_pixels = std::max(1.0f, std::floor(width * device_scale + 1e-4f));
    return device_pixels / device_scale;
}

BorderWidths snap_border_widths(const BorderWidths& widths, float device_scale) {
    return BorderWidths{snap_border_width(widths.top, device_scale),
                        snap_border_width(widths.right, device_scale),
                        snap_border_width(widths.bottom, device_scale),
                        snap_border_width(widths.left, device_scale)};
}

static bool same_color(const rhi::Color& a, const rhi::Color& b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static std::array<std::optional<rhi::Color>, 4>
resolve_border_colors(const style::ComputedStyle& style, const rhi::Color& current_color) {
    const bool rtl = is_rtl(style);
    const auto inline_color = [&style, &current_color](style::PropertyRef logical,
                                                       style::PropertyRef physical) {
        return color_value(style, style.contains(logical.id) ? logical.id : physical.id,
                           current_color);
    };
    return {color_value(style, "border-top-color", current_color),
            inline_color(rtl ? style::PropertyId::BorderInlineStartColor
                             : style::PropertyId::BorderInlineEndColor,
                         "border-right-color"),
            color_value(style, "border-bottom-color", current_color),
            inline_color(rtl ? style::PropertyId::BorderInlineEndColor
                             : style::PropertyId::BorderInlineStartColor,
                         "border-left-color")};
}

std::array<std::optional<rhi::Color>, 4> border_colors(const style::ComputedStyle& style,
                                                       const rhi::Color& current_color) {
    const ParsedPaintStyle& parsed = parsed_paint_style(style);
    // `currentColor` is folded in against the style's own colour; a caller that resolves against
    // another one (none today) takes the uncached path.
    return same_color(current_color, parsed.current) ? parsed.border_colors
                                                     : resolve_border_colors(style, current_color);
}

std::array<BorderLineStyle, 4> border_line_styles(const style::ComputedStyle& style) {
    return parsed_paint_style(style).border_styles;
}

bool has_dashed_or_dotted_border(const style::ComputedStyle& style) {
    const ParsedPaintStyle& parsed = parsed_paint_style(style);
    for (const BorderLineStyle line_style : parsed.border_styles) {
        if (line_style != BorderLineStyle::Solid) {
            return true;
        }
    }
    return false;
}

std::optional<rhi::Color> background_color(const style::ComputedStyle& style,
                                           const rhi::Color& current_color) {
    const ParsedPaintStyle& parsed = parsed_paint_style(style);
    return same_color(current_color, parsed.current)
               ? parsed.background
               : color_value(style, "background-color", current_color);
}

float opacity_value(const style::ComputedStyle& style) {
    return parsed_paint_style(style).opacity;
}

rhi::Color current_color(const style::ComputedStyle& style) {
    return parsed_paint_style(style).current;
}

static void resolve_corner_radii(const style::ComputedStyle& style, ParsedPaintStyle& parsed) {
    static constexpr style::PropertyId kRadiusIds[4] = {
        style::PropertyId::BorderTopLeftRadius, style::PropertyId::BorderTopRightRadius,
        style::PropertyId::BorderBottomRightRadius, style::PropertyId::BorderBottomLeftRadius};
    for (int index = 0; index < 4; ++index) {
        const auto value = style.effective_typed(kRadiusIds[index]);
        if (value && value->tag == style::ValueTag::Percent) {
            const float percent = value->as_float();
            if (std::isfinite(percent) && percent >= 0.0f) {
                parsed.corner_radii[index] = percent / 100.0f;
                parsed.radius_percent |= static_cast<std::uint8_t>(1u << index);
            }
        } else if (const auto px = typed_px_length(style, kRadiusIds[index])) {
            parsed.corner_radii[index] = *px;
        } else if (style.find(kRadiusIds[index]) != nullptr) {
            // A missing radius (bare style) is 0; any other unit is not resolvable here.
            parsed.radius_supported = false;
        }
    }
}

// A declared logical inline longhand replaces the side it maps to for the direction, the rule
// layout applies (`collapse_edges`), so glyphs start where the box made room for them.
static void resolve_padding(const style::ComputedStyle& style, ParsedPaintStyle& parsed) {
    const bool rtl = is_rtl(style);
    const auto side = [&style, &parsed](style::PropertyRef property, std::uint8_t bit) {
        const auto typed = style.effective_typed(property.id);
        if (typed &&
            (typed->tag == style::ValueTag::Percent || typed->tag == style::ValueTag::Ref ||
             typed->tag == style::ValueTag::InlineRef ||
             (typed->tag == style::ValueTag::Length && !constant_px(*typed)))) {
            parsed.relative_padding |= bit;
        }
        return length_value(style, property).value_or(0.0f);
    };
    constexpr style::PropertyRef kStart{"padding-inline-start"};
    constexpr style::PropertyRef kEnd{"padding-inline-end"};
    const style::PropertyRef left = rtl ? kEnd : kStart;
    const style::PropertyRef right = rtl ? kStart : kEnd;
    parsed.padding_left =
        side(style.contains(left.id) ? left : style::PropertyRef{"padding-left"}, kPadLeft);
    parsed.padding_right =
        side(style.contains(right.id) ? right : style::PropertyRef{"padding-right"}, kPadRight);
    parsed.padding_top = side("padding-top", kPadTop);
    parsed.padding_bottom = side("padding-bottom", kPadBottom);
}

static bool declares_shadow(const style::ComputedStyle& style, style::PropertyId id) {
    if (const auto* overlay = style.paint_overlay()) {
        if (id == style::PropertyId::BoxShadow && overlay->box_shadow) {
            return overlay->box_shadow->count != 0;
        }
        if (id == style::PropertyId::TextShadow && overlay->text_shadow) {
            return overlay->text_shadow->count != 0;
        }
    }
    if (const auto typed = style.effective_typed(id)) {
        if (typed->tag == style::ValueTag::Ref || typed->tag == style::ValueTag::InlineRef) {
            return true;
        }
        if (typed->tag == style::ValueTag::Keyword ||
            typed->tag == style::ValueTag::InlineKeyword) {
            return style.keyword(id) != style::Keyword::None;
        }
        return false;
    }
    const style::StyleValue value = style.find(id); // raw/default text (no derived path)
    if (value == nullptr) {
        return false;
    }
    const std::string_view text = trim(*value);
    return !text.empty() && !style::keyword_equals(lower(text), "none");
}

// The declared `mask-image` text (nullopt for an undeclared or empty value), stored verbatim so
// `has_mask_image` can key the layer cache on it. The paint verdict is `has_mask_image`'s.
static std::optional<std::string_view> declared_mask_image(const style::ComputedStyle& style) {
    if (const auto text = style.aggregate_text(style::PropertyId::MaskImage)) {
        if (trim(*text).empty()) {
            return std::nullopt;
        }
        return *text;
    }
    const std::string_view keyword = keyword_text(style, style::PropertyId::MaskImage);
    if (!keyword.empty()) {
        return keyword;
    }
    const style::StyleValue image = style.find(style::PropertyId::MaskImage);
    if (image == nullptr || trim(*image).empty()) {
        return std::nullopt;
    }
    return std::string_view{*image};
}

static bool resolve_clips_children(const style::ComputedStyle& style) {
    static constexpr style::PropertyId kOverflowIds[2] = {style::PropertyId::OverflowX,
                                                          style::PropertyId::OverflowY};
    for (int i = 0; i < 2; ++i) {
        const style::Keyword keyword = style.keyword(kOverflowIds[i]);
        if (keyword != style::Keyword::Other && keyword != style::Keyword::Visible) {
            // hidden/clip/scroll/auto all clip: the paint pass has no scrolling, so the visible
            // child region is the border box for every non-visible overflow value.
            return true;
        }
    }
    return false;
}

const ParsedPaintStyle& parsed_paint_style(const style::ComputedStyle& style) {
    return style.derived<ParsedPaintStyle>(
        style::ComputedStyle::DerivedSlot::Paint, [](const style::ComputedStyle& source) {
            ParsedPaintStyle parsed;
            parsed.current = resolve_current_color(source);
            parsed.opacity = resolve_opacity(source);
            parsed.background = color_value(source, "background-color", parsed.current);
            resolve_corner_radii(source, parsed);
            const BorderWidths widths = resolve_border_widths(source);
            parsed.border_top = widths.top;
            parsed.border_right = widths.right;
            parsed.border_bottom = widths.bottom;
            parsed.border_left = widths.left;
            parsed.border_colors = resolve_border_colors(source, parsed.current);
            parsed.border_styles = resolve_border_line_styles(source);
            resolve_padding(source, parsed);
            parsed.clips_children = resolve_clips_children(source);
            parsed.has_box_shadow = declares_shadow(source, style::PropertyId::BoxShadow);
            parsed.has_text_shadow = declares_shadow(source, style::PropertyId::TextShadow);
            // The style's own entries, not `raw`: `raw` falls back to the registry default, which
            // is `none` or `auto` for these, so a lookup that includes it is non-null for every
            // node and the flag would never say no. The delta never stores a value equal to its
            // default.
            parsed.has_z_index = source.contains(style::PropertyRef{"z-index"}.id);
            parsed.has_transform = source.contains(style::PropertyRef{"transform"}.id) ||
                                   source.contains(style::PropertyRef{"translate"}.id) ||
                                   source.contains(style::PropertyRef{"rotate"}.id) ||
                                   source.contains(style::PropertyRef{"scale"}.id);
            const style::SampledPaintValues* const overlay = source.paint_overlay();
            parsed.has_filter = source.contains(style::PropertyRef{"filter"}.id) ||
                                (overlay != nullptr && overlay->filter.has_value());
            parsed.has_backdrop_filter =
                source.contains(style::PropertyRef{"backdrop-filter"}.id) ||
                source.contains(style::PropertyRef{"-webkit-backdrop-filter"}.id) ||
                (overlay != nullptr && overlay->backdrop_filter.has_value());
            parsed.has_background_image =
                source.contains(style::PropertyRef{"background-image"}.id) ||
                (overlay != nullptr && overlay->background_image.has_value());
            parsed.mask_image = declared_mask_image(source);
            if (const auto image = source.keyword_or_raw(style::PropertyId::BackgroundImage)) {
                if (auto url = style::list_style_image_from_text(*image)) {
                    parsed.background_url = std::move(url->asset);
                }
            }
            if (const auto image = source.keyword_or_raw(style::PropertyId::MaskImage)) {
                if (auto url = style::list_style_image_from_text(*image)) {
                    parsed.mask_url = std::move(url->asset);
                }
            }
            parsed.background_clip_text = style::keyword_equals(
                keyword_text(source, style::PropertyId::BackgroundClip), "text");
            // `has_mask_image` stays false until the paint pass resolves it through the layer
            // cache (paint_gradient.cpp); the cache miss parses once and stores the verdict
            // back here. No cache reaches this build, so parsing here would bypass it.
            // `mix-blend-mode` (Compositing 1 section 5): the style grammar mapped onto the
            // renderer's mode ids, so the paint pass and the composite share one table. A
            // missing or invalid value reads as the initial `normal`.
            {
                const std::string_view blend_keyword =
                    keyword_text(source, style::PropertyId::MixBlendMode);
                const style::BlendMode mode = blend_keyword.empty()
                                                  ? style::BlendMode::Normal
                                                  : style::blend_mode_from_text(blend_keyword);
                parsed.blend_mode =
                    static_cast<rendering::gpu::LayerBlendMode>(static_cast<unsigned char>(mode));
            }
            parsed.border_collapse =
                source.keyword(style::PropertyId::BorderCollapse) == style::Keyword::Collapse;
            parsed.has_outline = source.contains(style::PropertyRef{"outline-style"}.id);
            parsed.has_clip_path = source.contains(style::PropertyRef{"clip-path"}.id) ||
                                   (overlay != nullptr && overlay->clip_path.has_value());
            return parsed;
        });
}

float font_size_value(const style::ComputedStyle& style) {
    const std::optional<float> size = length_value(style, "font-size");
    return size.value_or(16.0f);
}

int font_weight_value(const style::ComputedStyle& style) {
    if (const auto typed = typed_number(style, style::PropertyId::FontWeight)) {
        return std::clamp(static_cast<int>(std::lround(*typed)), 1, 1000);
    }
    return 400;
}

} // namespace tessera::ui::paint::detail
