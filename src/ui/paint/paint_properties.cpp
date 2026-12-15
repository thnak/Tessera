// SPDX-License-Identifier: MIT

#include "paint_properties.hpp"
#include "paint_typed.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/background_layers.hpp"
#include "tessera/ui/style/blend_mode.hpp"
#include "tessera/ui/style/color.hpp"
#include "tessera/ui/style/parse_counters.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::paint::detail {

using tessera::detail::lower;
using tessera::detail::parse_number;
using tessera::detail::trim;
namespace {

bool parse_number(std::string_view text, float& value) {
    tessera::ui::style::count_parse(tessera::ui::style::ParseKind::Number);
    const std::string token(trim(text));
    if (token.empty()) {
        return false;
    }
    char* end = nullptr;
    const float parsed = std::strtof(token.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    value = parsed;
    return true;
}

style::StyleValue raw(const style::ComputedStyle& style, const char* property) {
    // Every caller passes a lower-case literal, so skip the per-call upper-case scan `find` does.
    return style.find_normalized(property);
}

std::optional<rhi::Color> from_style_color(const style::ColorRgba& color) {
    return rhi::Color{color.r, color.g, color.b, color.a};
}

} // namespace

namespace {

std::optional<float> length_text(style::StyleValue text) {
    if (text == nullptr) {
        return std::nullopt;
    }
    std::string_view token = trim(*text);
    if (token.empty()) {
        return std::nullopt;
    }
    if (token.size() > 2 && token.substr(token.size() - 2) == "px") {
        token = trim(token.substr(0, token.size() - 2));
    } else if (std::isalpha(static_cast<unsigned char>(token.back())) != 0 || token.back() == '%') {
        return std::nullopt;
    }

    float value = 0.0f;
    if (!parse_number(token, value) || value < 0.0f) {
        return std::nullopt;
    }
    return value;
}

bool paints_border_text(style::StyleValue style_text) {
    if (style_text == nullptr) {
        return false;
    }
    const std::string keyword = lower(trim(*style_text));
    return !keyword.empty() && keyword != "none" && keyword != "hidden";
}

bool paints_border(const style::ComputedStyle& style, style::PropertyId id, const char* name) {
    const std::string_view keyword = typed_keyword(style, id);
    if (!keyword.empty()) {
        return keyword != "none" && keyword != "hidden";
    }
    return paints_border_text(raw(style, name));
}

std::optional<rhi::Color> color_text_value(style::StyleValue text,
                                           const rhi::Color& current_color) {
    if (text == nullptr) {
        return std::nullopt;
    }
    if (lower(trim(*text)) == "currentcolor") {
        return current_color;
    }
    const style::ColorParseResult parsed = style::parse_color(*text);
    if (!parsed.ok) {
        return std::nullopt;
    }
    return from_style_color(parsed.color);
}

} // namespace

std::optional<float> length_value(const style::ComputedStyle& style, const char* property) {
    if (const style::PropertyId id = style::property_id(property); id != style::PropertyId::Count) {
        if (const auto typed = typed_px_length(style, id)) {
            return typed;
        }
    }
    return length_text(raw(style, property));
}

static float parse_opacity(const style::ComputedStyle& style) {
    if (const auto typed = typed_number(style, style::PropertyId::Opacity)) {
        return std::clamp(*typed, 0.0f, 1.0f);
    }
    const auto text = raw(style, "opacity");
    if (text == nullptr) {
        return 1.0f;
    }
    float value = 1.0f;
    if (!parse_number(*text, value)) {
        return 1.0f;
    }
    return std::clamp(value, 0.0f, 1.0f);
}

std::optional<rhi::Color> color_value(const style::ComputedStyle& style, const char* property,
                                      const rhi::Color& current_color) {
    if (const style::PropertyId id = style::property_id(property); id != style::PropertyId::Count) {
        if (const auto typed = style.typed_color(id)) {
            return from_style_color(*typed);
        }
        const std::string_view keyword = typed_keyword(style, id);
        if (!keyword.empty()) {
            return keyword == "currentcolor" ? std::optional<rhi::Color>{current_color}
                                             : std::nullopt;
        }
    }
    return color_text_value(raw(style, property), current_color);
}

static rhi::Color parse_current_color(const style::ComputedStyle& style) {
    if (const auto typed = style.typed_color(style::PropertyId::Color)) {
        return from_style_color(*typed).value_or(rhi::Color{0.0f, 0.0f, 0.0f, 1.0f});
    }
    const auto text = raw(style, "color");
    if (text != nullptr) {
        const style::ColorParseResult parsed = style::parse_color(*text);
        if (parsed.ok) {
            return from_style_color(parsed.color).value();
        }
    }
    // CSS drops an invalid declaration, so the inherited/initial value (black) applies.
    return rhi::Color{0.0f, 0.0f, 0.0f, 1.0f};
}

float border_width(const style::ComputedStyle& style, const char* width_property,
                   const char* style_property) {
    const style::PropertyId style_id = style::property_id(style_property);
    if (style_id != style::PropertyId::Count ? !paints_border(style, style_id, style_property)
                                             : !paints_border_text(raw(style, style_property))) {
        return 0.0f;
    }
    const style::PropertyId width_id = style::property_id(width_property);
    if (width_id != style::PropertyId::Count) {
        if (const auto typed = typed_px_length(style, width_id)) {
            return *typed;
        }
    }
    return length_text(raw(style, width_property)).value_or(0.0f);
}

bool is_rtl(const style::ComputedStyle& style) {
    const std::string_view typed = typed_keyword(style, style::PropertyId::Direction);
    if (!typed.empty()) {
        return typed == "rtl";
    }
    const auto direction = raw(style, "direction");
    return direction != nullptr && lower(trim(*direction)) == "rtl";
}

static BorderWidths parse_border_widths(const style::ComputedStyle& style) {
    BorderWidths widths;
    widths.top = border_width(style, "border-top-width", "border-top-style");
    widths.bottom = border_width(style, "border-bottom-width", "border-bottom-style");

    // The inline-start side is the left edge in LTR and the right edge in RTL; a declared logical
    // longhand wins over the physical one it maps to (stylesheet-v1 section 11).
    const bool rtl = is_rtl(style);
    const auto inline_width = [&style](const char* logical_width, const char* logical_style,
                                       const char* physical_width, const char* physical_style) {
        const auto picked = [&style](const char* logical, const char* physical) {
            const style::StyleValue logical_value = raw(style, logical);
            return logical_value != nullptr ? logical_value : raw(style, physical);
        };
        const auto picked_width = [&]() -> std::optional<float> {
            if (raw(style, logical_width) != nullptr) {
                if (const style::PropertyId id = style::property_id(logical_width);
                    id != style::PropertyId::Count) {
                    if (const auto typed = typed_px_length(style, id)) {
                        return typed;
                    }
                }
            } else if (const style::PropertyId id = style::property_id(physical_width);
                       id != style::PropertyId::Count) {
                if (const auto typed = typed_px_length(style, id)) {
                    return typed;
                }
            }
            return length_text(picked(logical_width, physical_width));
        };
        return paints_border_text(picked(logical_style, physical_style))
                   ? picked_width().value_or(0.0f)
                   : 0.0f;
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
parse_border_colors(const style::ComputedStyle& style, const rhi::Color& current_color) {
    const bool rtl = is_rtl(style);
    const auto inline_color = [&style, &current_color](const char* logical, const char* physical) {
        return raw(style, logical) != nullptr ? color_value(style, logical, current_color)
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
                                                     : parse_border_colors(style, current_color);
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

static std::optional<float> parse_uniform_radius(const style::ComputedStyle& style) {
    static constexpr const char* kRadiusProperties[4] = {
        "border-top-left-radius", "border-top-right-radius", "border-bottom-right-radius",
        "border-bottom-left-radius"};
    float radii[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    for (int index = 0; index < 4; ++index) {
        const style::PropertyId id = style::property_id(kRadiusProperties[index]);
        if (const auto typed = typed_px_length(style, id)) {
            radii[index] = *typed;
            continue;
        }
        const auto text = raw(style, kRadiusProperties[index]);
        if (text == nullptr) {
            continue;
        }
        const std::optional<float> parsed = length_text(text); // one lookup, not two
        if (!parsed) {
            return std::nullopt;
        }
        radii[index] = *parsed;
    }
    if (radii[0] != radii[1] || radii[0] != radii[2] || radii[0] != radii[3]) {
        return std::nullopt;
    }
    return radii[0];
}

static bool declares_shadow(style::StyleValue value) {
    if (value == nullptr) {
        return false;
    }
    const std::string_view text = trim(*value);
    return !text.empty() && lower(text) != "none";
}

// The declared `mask-image` text (nullopt for an undeclared or empty value), stored verbatim so
// `has_mask_image` can key the layer cache on it. The paint verdict is `has_mask_image`'s.
static std::optional<std::string_view> declared_mask_image(const style::ComputedStyle& style) {
    const auto image = style.find(style::PropertyId::MaskImage);
    if (image == nullptr || trim(*image).empty()) {
        return std::nullopt;
    }
    return std::string_view{*image};
}

static bool parse_clips_children(const style::ComputedStyle& style) {
    static constexpr const char* kOverflowProperties[2] = {"overflow-x", "overflow-y"};
    static constexpr style::PropertyId kOverflowIds[2] = {style::PropertyId::OverflowX,
                                                          style::PropertyId::OverflowY};
    for (int i = 0; i < 2; ++i) {
        const std::string_view typed = typed_keyword(style, kOverflowIds[i]);
        if (!typed.empty()) {
            if (typed != "visible") {
                return true;
            }
            continue;
        }
        const auto text = raw(style, kOverflowProperties[i]);
        if (text == nullptr) {
            continue;
        }
        const std::string keyword = lower(trim(*text));
        if (!keyword.empty() && keyword != "visible") {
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
            parsed.current = parse_current_color(source);
            parsed.opacity = parse_opacity(source);
            parsed.background = color_value(source, "background-color", parsed.current);
            parsed.uniform_radius = parse_uniform_radius(source);
            for (int index = 0; index < 4; ++index) {
                parsed.corner_radii[index] =
                    length_value(source, kRadiusProperties[index]).value_or(0.0f);
            }
            const BorderWidths widths = parse_border_widths(source);
            parsed.border_top = widths.top;
            parsed.border_right = widths.right;
            parsed.border_bottom = widths.bottom;
            parsed.border_left = widths.left;
            parsed.border_colors = parse_border_colors(source, parsed.current);
            parsed.padding_left = length_value(source, "padding-left").value_or(0.0f);
            parsed.padding_right = length_value(source, "padding-right").value_or(0.0f);
            parsed.padding_top = length_value(source, "padding-top").value_or(0.0f);
            parsed.padding_bottom = length_value(source, "padding-bottom").value_or(0.0f);
            parsed.clips_children = parse_clips_children(source);
            parsed.has_box_shadow = declares_shadow(raw(source, "box-shadow"));
            parsed.has_text_shadow = declares_shadow(raw(source, "text-shadow"));
            // The style's own entries, not `raw`: `raw` falls back to the registry default, which
            // is `none` or `auto` for these, so a lookup that includes it is non-null for every
            // node and the flag would never say no. The delta never stores a value equal to its
            // default.
            parsed.has_z_index = source.contains("z-index");
            parsed.has_transform = source.contains("transform") || source.contains("translate") ||
                                   source.contains("rotate") || source.contains("scale");
            parsed.has_filter = source.contains("filter");
            parsed.has_backdrop_filter =
                source.contains("backdrop-filter") || source.contains("-webkit-backdrop-filter");
            parsed.has_background_image =
                source.find(style::PropertyId::BackgroundImage) != nullptr;
            parsed.mask_image = declared_mask_image(source);
            // `has_mask_image` stays false until the paint pass resolves it through the layer
            // cache (paint_gradient.cpp); the cache miss parses once and stores the verdict
            // back here. No cache reaches this build, so parsing here would bypass it.
            // `mix-blend-mode` (Compositing 1 section 5): the style grammar mapped onto the
            // renderer's mode ids, so the paint pass and the composite share one table. A
            // missing or invalid value reads as the initial `normal`.
            {
                const std::string_view blend_keyword =
                    typed_keyword(source, style::PropertyId::MixBlendMode);
                if (!blend_keyword.empty()) {
                    const style::BlendMode mode = style::parse_blend_mode(blend_keyword);
                    parsed.blend_mode = static_cast<rendering::gpu::LayerBlendMode>(
                        static_cast<unsigned char>(mode));
                } else {
                    const auto blend_text = source.find(style::PropertyId::MixBlendMode);
                    const style::BlendMode mode = blend_text != nullptr
                                                      ? style::parse_blend_mode(*blend_text)
                                                      : style::BlendMode::Normal;
                    parsed.blend_mode = static_cast<rendering::gpu::LayerBlendMode>(
                        static_cast<unsigned char>(mode));
                }
            }
            const std::string_view collapse_typed =
                typed_keyword(source, style::PropertyId::BorderCollapse);
            if (!collapse_typed.empty()) {
                parsed.border_collapse = collapse_typed == "collapse";
            } else {
                const auto collapse = raw(source, "border-collapse");
                parsed.border_collapse = collapse != nullptr && *collapse == "collapse";
            }
            parsed.has_outline = source.contains("outline-style");
            parsed.has_clip_path = source.contains("clip-path");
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
    const auto text = raw(style, "font-weight");
    if (text == nullptr) {
        return 400;
    }
    float weight = 0.0f;
    if (!parse_number(*text, weight)) {
        return 400;
    }
    return std::clamp(static_cast<int>(std::lround(weight)), 1, 1000);
}

} // namespace tessera::ui::paint::detail
