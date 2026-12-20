// SPDX-License-Identifier: MIT

#include "paint_properties.hpp"
#include "paint_typed.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/foundation/value/value_codec.hpp"
#include "tessera/ui/scene/node.hpp"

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
    const std::string_view keyword = keyword_text(style, id);
    return !keyword.empty() && !style::keyword_equals(keyword, "none") &&
           !style::keyword_equals(keyword, "hidden");
}

// Only `dashed` and `dotted` are stroked as segments; every other accepted line style (including a
// missing value) keeps the solid strip it painted before (issue #1885).
BorderLineStyle resolve_line_style(const style::ComputedStyle& style, style::PropertyId id) {
    const std::string_view keyword = keyword_text(style, id);
    if (style::keyword_equals(keyword, "dashed")) {
        return BorderLineStyle::Dashed;
    }
    if (style::keyword_equals(keyword, "dotted")) {
        return BorderLineStyle::Dotted;
    }
    return BorderLineStyle::Solid;
}

} // namespace

std::optional<float> length_value(const style::ComputedStyle& style, const char* property) {
    const style::PropertyId id = style::property_id(property);
    if (id == style::PropertyId::Count) {
        return std::nullopt;
    }
    return typed_px_length(style, id);
}

static float resolve_opacity(const style::ComputedStyle& style) {
    if (const auto typed = typed_number(style, style::PropertyId::Opacity)) {
        return std::clamp(*typed, 0.0f, 1.0f);
    }
    return 1.0f;
}

std::optional<rhi::Color> color_value(const style::ComputedStyle& style, const char* property,
                                      const rhi::Color& current_color) {
    const style::PropertyId id = style::property_id(property);
    if (id == style::PropertyId::Count) {
        return std::nullopt;
    }
    if (const auto typed = style.typed_color(id)) {
        return from_style_color(*typed);
    }
    const std::string_view keyword = keyword_text(style, id);
    if (!keyword.empty()) {
        return style::keyword_equals(keyword, "currentcolor")
                   ? std::optional<rhi::Color>{current_color}
                   : std::nullopt;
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

float border_width(const style::ComputedStyle& style, const char* width_property,
                   const char* style_property) {
    const style::PropertyId style_id = style::property_id(style_property);
    if (style_id == style::PropertyId::Count || !paints_border(style, style_id)) {
        return 0.0f;
    }
    const style::PropertyId width_id = style::property_id(width_property);
    if (width_id == style::PropertyId::Count) {
        return 0.0f;
    }
    return typed_px_length(style, width_id).value_or(0.0f);
}

bool is_rtl(const style::ComputedStyle& style) {
    return style::keyword_equals(keyword_text(style, style::PropertyId::Direction), "rtl");
}

static std::array<BorderLineStyle, 4>
resolve_border_line_styles(const style::ComputedStyle& style) {
    const bool rtl = is_rtl(style);
    const auto inline_style = [&style](const char* logical, const char* physical) {
        return style.contains(logical) ? resolve_line_style(style, style::property_id(logical))
                                       : resolve_line_style(style, style::property_id(physical));
    };
    return {resolve_line_style(style, style::PropertyId::BorderTopStyle),
            inline_style(rtl ? "border-inline-start-style" : "border-inline-end-style",
                         "border-right-style"),
            resolve_line_style(style, style::PropertyId::BorderBottomStyle),
            inline_style(rtl ? "border-inline-end-style" : "border-inline-start-style",
                         "border-left-style")};
}

static BorderWidths resolve_border_widths(const style::ComputedStyle& style) {
    BorderWidths widths;
    widths.top = border_width(style, "border-top-width", "border-top-style");
    widths.bottom = border_width(style, "border-bottom-width", "border-bottom-style");

    // The inline-start side is the left edge in LTR and the right edge in RTL; a declared logical
    // longhand wins over the physical one it maps to (stylesheet-v1 section 11).
    const bool rtl = is_rtl(style);
    const auto inline_width = [&style](const char* logical_width, const char* logical_style,
                                       const char* physical_width, const char* physical_style) {
        const char* width_name = style.contains(logical_width) ? logical_width : physical_width;
        const char* style_name = style.contains(logical_style) ? logical_style : physical_style;
        const style::PropertyId style_id = style::property_id(style_name);
        if (style_id == style::PropertyId::Count || !paints_border(style, style_id)) {
            return 0.0f;
        }
        const style::PropertyId width_id = style::property_id(width_name);
        if (width_id == style::PropertyId::Count) {
            return 0.0f;
        }
        return typed_px_length(style, width_id).value_or(0.0f);
    };
    widths.left = inline_width(rtl ? "border-inline-end-width" : "border-inline-start-width",
                               rtl ? "border-inline-end-style" : "border-inline-start-style",
                               "border-left-width", "border-left-style");
    widths.right = inline_width(rtl ? "border-inline-start-width" : "border-inline-end-width",
                                rtl ? "border-inline-start-style" : "border-inline-end-style",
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
    const auto inline_color = [&style, &current_color](const char* logical, const char* physical) {
        return style.contains(logical) ? color_value(style, logical, current_color)
                                       : color_value(style, physical, current_color);
    };
    return {color_value(style, "border-top-color", current_color),
            inline_color(rtl ? "border-inline-start-color" : "border-inline-end-color",
                         "border-right-color"),
            color_value(style, "border-bottom-color", current_color),
            inline_color(rtl ? "border-inline-end-color" : "border-inline-start-color",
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

static std::optional<float> resolve_uniform_radius(const style::ComputedStyle& style) {
    static constexpr style::PropertyId kRadiusIds[4] = {
        style::PropertyId::BorderTopLeftRadius, style::PropertyId::BorderTopRightRadius,
        style::PropertyId::BorderBottomRightRadius, style::PropertyId::BorderBottomLeftRadius};
    float radii[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    for (int index = 0; index < 4; ++index) {
        const std::optional<float> typed = typed_px_length(style, kRadiusIds[index]);
        if (!typed) {
            // A missing radius (bare style) is 0; a non-px/unsupported radius is not uniform.
            if (style.find(kRadiusIds[static_cast<std::size_t>(index)]) == nullptr) {
                continue;
            }
            return std::nullopt;
        }
        radii[index] = *typed;
    }
    if (radii[0] != radii[1] || radii[0] != radii[2] || radii[0] != radii[3]) {
        return std::nullopt;
    }
    return radii[0];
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
            const std::string_view keyword = style.typed_keyword(id);
            return !keyword.empty() && !style::keyword_equals(keyword, "none");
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
        const std::string_view keyword = keyword_text(style, kOverflowIds[i]);
        if (!keyword.empty() && !style::keyword_equals(keyword, "visible")) {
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
            static constexpr const char* kRadiusProperties[4] = {
                "border-top-left-radius", "border-top-right-radius", "border-bottom-right-radius",
                "border-bottom-left-radius"};
            ParsedPaintStyle parsed;
            parsed.current = resolve_current_color(source);
            parsed.opacity = resolve_opacity(source);
            parsed.background = color_value(source, "background-color", parsed.current);
            parsed.uniform_radius = resolve_uniform_radius(source);
            for (int index = 0; index < 4; ++index) {
                parsed.corner_radii[index] =
                    length_value(source, kRadiusProperties[index]).value_or(0.0f);
            }
            const BorderWidths widths = resolve_border_widths(source);
            parsed.border_top = widths.top;
            parsed.border_right = widths.right;
            parsed.border_bottom = widths.bottom;
            parsed.border_left = widths.left;
            parsed.border_colors = resolve_border_colors(source, parsed.current);
            parsed.border_styles = resolve_border_line_styles(source);
            parsed.padding_left = length_value(source, "padding-left").value_or(0.0f);
            parsed.padding_right = length_value(source, "padding-right").value_or(0.0f);
            parsed.padding_top = length_value(source, "padding-top").value_or(0.0f);
            parsed.padding_bottom = length_value(source, "padding-bottom").value_or(0.0f);
            parsed.clips_children = resolve_clips_children(source);
            parsed.has_box_shadow = declares_shadow(source, style::PropertyId::BoxShadow);
            parsed.has_text_shadow = declares_shadow(source, style::PropertyId::TextShadow);
            // The style's own entries, not `raw`: `raw` falls back to the registry default, which
            // is `none` or `auto` for these, so a lookup that includes it is non-null for every
            // node and the flag would never say no. The delta never stores a value equal to its
            // default.
            parsed.has_z_index = source.contains("z-index");
            parsed.has_transform = source.contains("transform") || source.contains("translate") ||
                                   source.contains("rotate") || source.contains("scale");
            const style::SampledPaintValues* const overlay = source.paint_overlay();
            parsed.has_filter =
                source.contains("filter") || (overlay != nullptr && overlay->filter.has_value());
            parsed.has_backdrop_filter =
                source.contains("backdrop-filter") || source.contains("-webkit-backdrop-filter") ||
                (overlay != nullptr && overlay->backdrop_filter.has_value());
            parsed.has_background_image =
                source.contains("background-image") ||
                (overlay != nullptr && overlay->background_image.has_value());
            parsed.mask_image = declared_mask_image(source);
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
            parsed.border_collapse = style::keyword_equals(
                keyword_text(source, style::PropertyId::BorderCollapse), "collapse");
            parsed.has_outline = source.contains("outline-style");
            parsed.has_clip_path = source.contains("clip-path") ||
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
