// SPDX-License-Identifier: MIT

#include "animation_paint_values.hpp"
#include "clip_path_interpolation.hpp"
#include "gradient_interpolation.hpp"
#include "keyframe_text.hpp"
#include "layer_geometry_interpolation.hpp"
#include "paint_sample_detail.hpp"
#include "shadow_interpolation.hpp"
#include "svg_paint_sample.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/animation/path_data_interpolation.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/transform/transform.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace tessera::ui::frame {

namespace {

constexpr float kPi = 3.14159265358979323846f;
// Below this a rotation/scale decomposition is ambiguous, so the matrix is held discrete instead.
constexpr float kScaleEpsilon = 1.0e-6f;
// Relative tolerance for the decomposition round trip. A skew (or a hand-written matrix() with one)
// has no translate/scale/rotate form; blending its entries would snap through a wrong shape.
constexpr float kDecompositionTolerance = 1.0e-4f;

constexpr const char* kBorderColorProperties[4] = {"border-top-color", "border-right-color",
                                                   "border-bottom-color", "border-left-color"};

// The type-normalized declaration carries its parsed value (ADR-085 slice 7f): opacity is a
// number, colours index the inline colour table, transforms an inline aggregate, and `none` the
// inline keyword. Runtime start normalizes keyframe declarations; callers that hand-build a
// declaration for capture parse it once through the same inline parser.
bool declaration_number(const style::Declaration& declaration, float& out) {
    const style::ComputedValue& typed = declaration.typed;
    if (typed.tag == style::ValueTag::Number || typed.tag == style::ValueTag::Integer) {
        out = typed.as_float();
        return true;
    }
    return false;
}

// `currentColor` stays unresolved here: the paint pass resolves it from the style it is painting,
// which already carries the interpolated `color`, so capturing it would freeze the wrong value.
std::optional<style::ColorRgba> declaration_color(const style::Declaration& declaration) {
    if (declaration.typed.tag == style::ValueTag::InlineColor) {
        return style::inline_typed_tables().colors.at(declaration.typed.payload);
    }
    return std::nullopt;
}

struct TransformInput {
    const style::TransformValue* value = nullptr;
    bool none = false;
};

std::optional<TransformInput> declaration_transform(const style::Declaration& declaration) {
    const style::ComputedValue& typed = declaration.typed;
    if (typed.tag == style::ValueTag::InlineRef) {
        const style::AggregateTable::Entry& entry =
            style::inline_typed_tables().aggregates.at(typed.payload);
        if (entry.kind == style::AggregateKind::Transform) {
            if (const auto* value = std::get_if<style::TransformValue>(&entry.value)) {
                return TransformInput{value, false};
            }
        }
        return std::nullopt;
    }
    if (typed.tag == style::ValueTag::InlineKeyword &&
        style::keyword_equals(style::symbols().name(style::Symbol{typed.payload}), "none")) {
        return TransformInput{nullptr, true};
    }
    return std::nullopt;
}

std::optional<TransformInput> declaration_transform_origin(const style::Declaration& declaration,
                                                           style::TransformOriginValue& out) {
    const style::ComputedValue& typed = declaration.typed;
    if (typed.tag != style::ValueTag::InlineRef) {
        return std::nullopt;
    }
    const style::AggregateTable::Entry& entry =
        style::inline_typed_tables().aggregates.at(typed.payload);
    if (entry.kind != style::AggregateKind::TransformOrigin) {
        return std::nullopt;
    }
    if (const auto* value = std::get_if<style::TransformOriginValue>(&entry.value)) {
        out = *value;
        return TransformInput{nullptr, false};
    }
    return std::nullopt;
}

struct TransformParts {
    float translate_x = 0.0f;
    float translate_y = 0.0f;
    float scale_x = 1.0f;
    float scale_y = 1.0f;
    float radians = 0.0f;
};

// Any affine matrix whose linear part is a rotation times a (possibly mirrored) scale reconstructs
// exactly from these parts, because the matrix translation is already the composed offset.
std::optional<TransformParts> decompose(const rendering::rhi::Mat3& matrix) {
    const float a = matrix.m[0];
    const float b = matrix.m[3];
    const float scale_x = std::hypot(a, b);
    if (!(scale_x > kScaleEpsilon) || !std::isfinite(scale_x)) {
        return std::nullopt;
    }
    const float radians = std::atan2(b, a);
    const float scale_y = (a * matrix.m[4] - b * matrix.m[1]) / scale_x;
    if (!std::isfinite(scale_y)) {
        return std::nullopt;
    }
    TransformParts parts;
    parts.translate_x = matrix.m[2];
    parts.translate_y = matrix.m[5];
    parts.scale_x = scale_x;
    parts.scale_y = scale_y;
    parts.radians = radians;

    // Validate the round trip: the off-diagonal entries must be pure rotate*scale, not a skew.
    const float cosine = std::cos(radians);
    const float sine = std::sin(radians);
    const float magnitude =
        std::max({1.0f, std::abs(scale_y), std::abs(matrix.m[1]), std::abs(matrix.m[4])});
    const float tolerance = kDecompositionTolerance * magnitude;
    if (std::abs(matrix.m[1] - (-scale_y * sine)) > tolerance ||
        std::abs(matrix.m[4] - (scale_y * cosine)) > tolerance) {
        return std::nullopt;
    }
    // Perspective terms this 2D representation cannot express (and never produces).
    if (std::abs(matrix.m[6]) > kDecompositionTolerance ||
        std::abs(matrix.m[7]) > kDecompositionTolerance) {
        return std::nullopt;
    }
    return parts;
}

rendering::rhi::Mat3 compose(const TransformParts& parts) {
    const float cosine = std::cos(parts.radians);
    const float sine = std::sin(parts.radians);
    rendering::rhi::Mat3 matrix;
    matrix.m[0] = parts.scale_x * cosine;
    matrix.m[1] = -parts.scale_y * sine;
    matrix.m[2] = parts.translate_x;
    matrix.m[3] = parts.scale_x * sine;
    matrix.m[4] = parts.scale_y * cosine;
    matrix.m[5] = parts.translate_y;
    return matrix;
}

// Shorter arc, so a rotation from 170deg to -170deg blends through 180deg instead of spinning back
// almost a full turn. Deterministic: the same pair always picks the same direction.
float wrap_radians(float angle) {
    while (angle > kPi) {
        angle -= 2.0f * kPi;
    }
    while (angle <= -kPi) {
        angle += 2.0f * kPi;
    }
    return angle;
}

rendering::rhi::Mat3 interpolate_matrix(const rendering::rhi::Mat3& from,
                                        const rendering::rhi::Mat3& to, float alpha) {
    if (alpha <= 0.0f) {
        return from;
    }
    if (alpha >= 1.0f) {
        return to;
    }
    const std::optional<TransformParts> previous = decompose(from);
    const std::optional<TransformParts> current = decompose(to);
    if (!previous || !current) {
        // Unrepresentable (skewed) transforms hold the current tick value rather than wobble.
        return to;
    }
    TransformParts blended;
    blended.translate_x =
        previous->translate_x + (current->translate_x - previous->translate_x) * alpha;
    blended.translate_y =
        previous->translate_y + (current->translate_y - previous->translate_y) * alpha;
    blended.scale_x = previous->scale_x + (current->scale_x - previous->scale_x) * alpha;
    blended.scale_y = previous->scale_y + (current->scale_y - previous->scale_y) * alpha;
    blended.radians =
        previous->radians + wrap_radians(current->radians - previous->radians) * alpha;
    return compose(blended);
}

float interpolate_number(float from, float to, float alpha) {
    if (alpha <= 0.0f) {
        return from;
    }
    if (alpha >= 1.0f) {
        return to;
    }
    return from + (to - from) * alpha;
}

std::optional<style::ColorRgba> interpolate_color(const std::optional<style::ColorRgba>& from,
                                                  const std::optional<style::ColorRgba>& to,
                                                  float alpha) {
    if (!from || !to) {
        return to;
    }
    if (alpha <= 0.0f) {
        return from;
    }
    if (alpha >= 1.0f) {
        return to;
    }
    return style::interpolate_color(*from, *to, alpha);
}

bool is_empty(const PaintSample& sample) {
    if (sample.transform || sample.opacity || sample.color || sample.background_color ||
        sample.paint || sample.raw_paint || sample.svg) {
        return false;
    }
    for (const auto& border : sample.border_colors) {
        if (border) {
            return false;
        }
    }
    return true;
}

template<typename T, typename Interp>
void blend_typed_field(std::optional<T>& out, const T* source, const std::optional<T>& target,
                       float fraction, Interp interp) {
    if (!target) {
        return;
    }
    if (source != nullptr && !(*source == *target)) {
        if (const auto mixed = interp(*source, *target, fraction)) {
            out = *mixed;
            return;
        }
    }
    out = *target;
}

std::optional<std::string>
blend_verbatim(const std::optional<std::string>& from, const std::optional<std::string>& to,
               bool (*interpolate_into)(std::string&, std::string_view, std::string_view, double),
               double fraction) {
    if (!to) {
        return std::nullopt;
    }
    if (from && *from != *to) {
        std::string mixed;
        if (interpolate_into(mixed, *from, *to, fraction)) {
            return mixed;
        }
    }
    return to;
}

} // namespace
void capture_paint_sample(PaintSamples& samples, const Node& scene_node,
                          const std::vector<style::Declaration>& declarations,
                          const style::TransformValue* sampled_transform,
                          const std::shared_ptr<const style::SampledPaintValues>& sampled_paint,
                          const std::shared_ptr<const style::SampledRawPaintValues>& sampled_raw) {
    if (declarations.empty()) {
        return;
    }
    style::TransformOriginValue origin_value;
    bool has_origin = false;
    for (const style::Declaration& declaration : declarations) {
        if (style::property_id(declaration.property) == style::PropertyId::TransformOrigin) {
            has_origin = declaration_transform_origin(declaration, origin_value).has_value();
        }
    }
    const style::TransformOriginValue* origin = has_origin ? &origin_value : nullptr;

    PaintSample captured;
    style::SampledPaintValues extra_typed;
    style::SampledRawPaintValues extra_raw;
    bool have_extra_typed = false;
    bool have_extra_raw = false;
    for (const style::Declaration& declaration : declarations) {
        const std::string& property = declaration.property;
        const style::PropertyId id = style::property_id(property);
        if (paint_sample_detail::paint_only_property(id)) {
            const bool in_paint = sampled_paint != nullptr &&
                                  paint_sample_detail::paint_field_present(*sampled_paint, id);
            const bool in_raw =
                sampled_raw != nullptr && paint_sample_detail::raw_field_present(*sampled_raw, id);
            if (!in_paint && !in_raw) {
                paint_sample_detail::extract_paint_value(declaration, id, extra_typed, extra_raw,
                                                         have_extra_typed, have_extra_raw);
            }
            continue;
        }
        if (id == style::PropertyId::Transform) {
            const TransformInput* typed_transform = nullptr;
            TransformInput from_declaration;
            if (sampled_transform != nullptr) {
                typed_transform = &(from_declaration = TransformInput{sampled_transform, false});
            } else if (const auto declared = declaration_transform(declaration)) {
                from_declaration = *declared;
                typed_transform = &from_declaration;
            }
            if (typed_transform != nullptr) {
                captured.transform = style::compute_transform(
                    typed_transform->none ? nullptr : typed_transform->value, origin, nullptr,
                    nullptr, nullptr, scene_node.bounds().width, scene_node.bounds().height);
            }
        } else if (id == style::PropertyId::Opacity) {
            float value = 1.0f;
            if (declaration_number(declaration, value)) {
                captured.opacity = std::clamp(value, 0.0f, 1.0f);
            }
        } else if (id == style::PropertyId::Color) {
            if (std::optional<style::ColorRgba> color = declaration_color(declaration)) {
                captured.color = *color;
            }
        } else if (id == style::PropertyId::BackgroundColor) {
            if (std::optional<style::ColorRgba> color = declaration_color(declaration)) {
                captured.background_color = *color;
            }
        } else {
            for (int index = 0; index < 4; ++index) {
                if (id == style::property_id(kBorderColorProperties[index])) {
                    if (std::optional<style::ColorRgba> color = declaration_color(declaration)) {
                        captured.border_colors[static_cast<std::size_t>(index)] = *color;
                    }
                    break;
                }
            }
        }
    }
    captured.paint = paint_sample_detail::merge_paint_values(sampled_paint, std::move(extra_typed),
                                                             have_extra_typed);
    captured.raw_paint =
        paint_sample_detail::merge_raw_values(sampled_raw, std::move(extra_raw), have_extra_raw);
    captured.svg = capture_svg_paint(declarations);
    if (!is_empty(captured)) {
        samples[scene_node.id()] = std::move(captured);
    }
}

PaintSamples interpolate_paint_samples(const PaintSamples& previous, const PaintSamples& current,
                                       double alpha) {
    PaintSamples result;
    interpolate_paint_samples_into(result, previous, current, alpha);
    return result;
}

void interpolate_paint_samples_into(PaintSamples& result, const PaintSamples& previous,
                                    const PaintSamples& current, double alpha) {
    result.clear();
    const float fraction =
        static_cast<float>(std::clamp(std::isfinite(alpha) ? alpha : 0.0, 0.0, 1.0));
    for (const auto& [node, target] : current) {
        const PaintSample* source = nullptr;
        if (const auto found = previous.find(node); found != previous.end()) {
            source = &found->second;
        }
        PaintSample blended;
        if (source != nullptr && source->transform && target.transform) {
            blended.transform = interpolate_matrix(*source->transform, *target.transform, fraction);
        } else {
            blended.transform = target.transform;
        }
        if (source != nullptr && source->opacity && target.opacity) {
            blended.opacity = interpolate_number(*source->opacity, *target.opacity, fraction);
        } else {
            blended.opacity = target.opacity;
        }
        blended.color =
            interpolate_color(source ? source->color : std::nullopt, target.color, fraction);
        blended.background_color = interpolate_color(
            source ? source->background_color : std::nullopt, target.background_color, fraction);
        for (std::size_t index = 0; index < blended.border_colors.size(); ++index) {
            blended.border_colors[index] =
                interpolate_color(source ? source->border_colors[index] : std::nullopt,
                                  target.border_colors[index], fraction);
        }
        if (target.paint) {
            const style::SampledPaintValues* src =
                source != nullptr ? source->paint.get() : nullptr;
            style::SampledPaintValues out;
            blend_typed_field(
                out.box_shadow, src ? (src->box_shadow ? &*src->box_shadow : nullptr) : nullptr,
                target.paint->box_shadow, fraction,
                [](const style::BoxShadowListValue& a, const style::BoxShadowListValue& b,
                   float f) { return animation::interpolate_box_shadow_typed(a, b, f); });
            blend_typed_field(
                out.text_shadow, src ? (src->text_shadow ? &*src->text_shadow : nullptr) : nullptr,
                target.paint->text_shadow, fraction,
                [](const style::TextShadowListValue& a, const style::TextShadowListValue& b,
                   float f) { return animation::interpolate_text_shadow_typed(a, b, f); });
            blend_typed_field(
                out.clip_path, src ? (src->clip_path ? &*src->clip_path : nullptr) : nullptr,
                target.paint->clip_path, fraction,
                [](const style::ClipPathValue& a, const style::ClipPathValue& b, float f) {
                    return animation::interpolate_clip_path_typed(a, b, f);
                });
            blend_typed_field(
                out.background_image,
                src ? (src->background_image ? &*src->background_image : nullptr) : nullptr,
                target.paint->background_image, fraction,
                [](const style::BackgroundLayerList& a, const style::BackgroundLayerList& b,
                   float f) { return animation::interpolate_background_image_typed(a, b, f); });
            blend_typed_field(
                out.background_size,
                src ? (src->background_size ? &*src->background_size : nullptr) : nullptr,
                target.paint->background_size, fraction,
                [](const style::LayerSizeList& a, const style::LayerSizeList& b, float f) {
                    return animation::interpolate_background_size_typed(a, b, f);
                });
            blend_typed_field(
                out.background_position,
                src ? (src->background_position ? &*src->background_position : nullptr) : nullptr,
                target.paint->background_position, fraction,
                [](const style::LayerPositionList& a, const style::LayerPositionList& b, float f) {
                    return animation::interpolate_background_position_typed(a, b, f);
                });
            blend_typed_field(
                out.path_data, src ? (src->path_data ? &*src->path_data : nullptr) : nullptr,
                target.paint->path_data, fraction,
                [](const style::PathDataValue& a, const style::PathDataValue& b, float f) {
                    return animation::interpolate_path_data_typed(a, b, f);
                });
            // Discrete or held properties: the current tick owns them.
            out.background_repeat = target.paint->background_repeat;
            out.filter = target.paint->filter;
            out.backdrop_filter = target.paint->backdrop_filter;
            out.mask_image = target.paint->mask_image;
            if (!out.empty()) {
                blended.paint = std::make_shared<const style::SampledPaintValues>(std::move(out));
            }
        }
        if (target.svg) {
            blended.svg = blend_svg_paint(source != nullptr ? source->svg.get() : nullptr,
                                          target.svg, fraction);
        }
        if (target.raw_paint) {
            const style::SampledRawPaintValues* src =
                source != nullptr ? source->raw_paint.get() : nullptr;
            style::SampledRawPaintValues out;
            out.box_shadow =
                blend_verbatim(src ? src->box_shadow : std::nullopt, target.raw_paint->box_shadow,
                               animation::interpolate_box_shadow_into, fraction);
            out.text_shadow =
                blend_verbatim(src ? src->text_shadow : std::nullopt, target.raw_paint->text_shadow,
                               animation::interpolate_text_shadow_into, fraction);
            out.clip_path =
                blend_verbatim(src ? src->clip_path : std::nullopt, target.raw_paint->clip_path,
                               animation::interpolate_clip_path_into, fraction);
            out.background_image = blend_verbatim(src ? src->background_image : std::nullopt,
                                                  target.raw_paint->background_image,
                                                  animation::interpolate_gradient_into, fraction);
            out.background_size = blend_verbatim(
                src ? src->background_size : std::nullopt, target.raw_paint->background_size,
                animation::interpolate_layer_length_list_into, fraction);
            out.background_position =
                blend_verbatim(src ? src->background_position : std::nullopt,
                               target.raw_paint->background_position,
                               animation::interpolate_layer_length_list_into, fraction);
            out.filter = target.raw_paint->filter;
            out.backdrop_filter = target.raw_paint->backdrop_filter;
            out.mask_image = target.raw_paint->mask_image;
            out.background_repeat = target.raw_paint->background_repeat;
            if (target.raw_paint->path_data) {
                const std::string& from =
                    src && src->path_data ? *src->path_data : *target.raw_paint->path_data;
                std::string mixed;
                animation::interpolate_keyframe_value_into(
                    mixed, "d", from, *target.raw_paint->path_data, fraction, nullptr);
                out.path_data = std::move(mixed);
            }
            if (!out.empty()) {
                blended.raw_paint =
                    std::make_shared<const style::SampledRawPaintValues>(std::move(out));
            }
        }
        result[node] = std::move(blended);
    }
}

} // namespace tessera::ui::frame
