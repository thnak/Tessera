// SPDX-License-Identifier: MIT

#include "clip_path_interpolation.hpp"
#include "gradient_interpolation.hpp"
#include "layer_geometry_interpolation.hpp"
#include "shadow_interpolation.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/computed_value.hpp"
#include "tessera/ui/style/symbol.hpp"
#include "tessera/ui/style/transform.hpp"

#include <algorithm>
#include <cmath>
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
        style::symbols().name(style::Symbol{typed.payload}) == "none") {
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
        sample.box_shadow || sample.text_shadow || sample.clip_path || sample.background_image ||
        sample.filter || sample.backdrop_filter || sample.mask_image || sample.background_size ||
        sample.background_position || sample.background_repeat) {
        return false;
    }
    for (const auto& border : sample.border_colors) {
        if (border) {
            return false;
        }
    }
    return true;
}

} // namespace

void capture_paint_sample(PaintSamples& samples, const Node& scene_node,
                          const std::vector<style::Declaration>& declarations,
                          const style::TransformValue* sampled_transform) {
    if (declarations.empty()) {
        return;
    }
    // `transform-origin` may come after `transform` in the same list; resolve the whole tick's
    // origin first so the matrix does not depend on declaration order.
    style::TransformOriginValue origin_value;
    bool has_origin = false;
    for (const style::Declaration& declaration : declarations) {
        if (declaration.property == "transform-origin") {
            has_origin = declaration_transform_origin(declaration, origin_value).has_value();
        }
    }
    const style::TransformOriginValue* origin = has_origin ? &origin_value : nullptr;

    PaintSample captured;
    for (const style::Declaration& declaration : declarations) {
        const std::string& property = declaration.property;
        if (property == "transform") {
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
        } else if (property == "opacity") {
            float value = 1.0f;
            if (declaration_number(declaration, value)) {
                captured.opacity = std::clamp(value, 0.0f, 1.0f);
            }
        } else if (property == "color") {
            if (std::optional<style::ColorRgba> color = declaration_color(declaration)) {
                captured.color = *color;
            }
        } else if (property == "background-color") {
            if (std::optional<style::ColorRgba> color = declaration_color(declaration)) {
                captured.background_color = *color;
            }
        } else if (property == "box-shadow") {
            // Paint-only (issue #1731): the reach damages, it never lays out. Carried verbatim -
            // a `none` value is a real sample (it clears the authoritative shadow), and a
            // malformed one parses to no shadow at paint, exactly like a bad declaration.
            captured.box_shadow = declaration.value;
        } else if (property == "text-shadow" || property == "clip-path" ||
                   property == "background-image" || property == "background-size" ||
                   property == "background-position" || property == "background-repeat" ||
                   property == "filter" || property == "backdrop-filter" ||
                   property == "mask-image") {
            // The rest of the paint-only whitelist (issue #1738, #1883 slice 5), carried verbatim
            // like `box-shadow` above: the paint pass owns each grammar and re-parses the text, a
            // `none` clears the authoritative value, and a malformed value paints nothing.
            // `background-size`/`background-position` blend as length lists, while
            // `filter`/`backdrop-filter`/`mask-image`/`background-repeat` have no interpolator
            // and hold the current tick.
            std::optional<std::string>& slot =
                property == "text-shadow"           ? captured.text_shadow
                : property == "clip-path"           ? captured.clip_path
                : property == "background-image"    ? captured.background_image
                : property == "background-size"     ? captured.background_size
                : property == "background-position" ? captured.background_position
                : property == "background-repeat"   ? captured.background_repeat
                : property == "filter"              ? captured.filter
                : property == "backdrop-filter"     ? captured.backdrop_filter
                                                    : captured.mask_image;
            slot = declaration.value;
        } else {
            for (int index = 0; index < 4; ++index) {
                if (property == kBorderColorProperties[index]) {
                    if (std::optional<style::ColorRgba> color = declaration_color(declaration)) {
                        captured.border_colors[static_cast<std::size_t>(index)] = *color;
                    }
                    break;
                }
            }
        }
    }
    // Layout- and text-feeding declarations leave no entry, so a width/font animation is provably
    // invisible to the interpolation view.
    if (!is_empty(captured)) {
        samples[scene_node.id()] = captured;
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
        // A field the current tick no longer sets is dropped, not held: the caller's style provider
        // owns the reverted value, and holding the last animated one would override it forever.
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
        // A shadow list blends with the animation shadow interpolator (the same one that sampled
        // the two ticks), so a render between ticks shows the shadow midway. A pair it cannot
        // blend (mixed `inset`, `currentColor`) holds the current tick's value, the discrete
        // fallback the sampler itself uses - never an empty clear.
        if (target.box_shadow) {
            blended.box_shadow = target.box_shadow;
            if (source != nullptr && source->box_shadow &&
                *source->box_shadow != *target.box_shadow) {
                std::string mixed;
                if (animation::interpolate_box_shadow_into(mixed, *source->box_shadow,
                                                           *target.box_shadow, fraction)) {
                    blended.box_shadow = std::move(mixed);
                }
            }
        }
        // The extended verbatim properties (issue #1738) follow the same rule: blend through the
        // property interpolator when the pair blends, hold the current tick when it does not.
        // `filter`, `backdrop-filter` and `mask-image` have no interpolator, so they always hold
        // the current tick - the discrete switch the sampler itself would use.
        const auto blend_verbatim = [&](const std::optional<std::string>& from,
                                        const std::optional<std::string>& to,
                                        bool (*interpolate_into)(std::string&, std::string_view,
                                                                 std::string_view, double)) {
            if (!to) {
                return std::optional<std::string>{};
            }
            if (from && *from != *to) {
                std::string mixed;
                if (interpolate_into(mixed, *from, *to, fraction)) {
                    return std::optional<std::string>{std::move(mixed)};
                }
            }
            return to;
        };
        blended.text_shadow =
            blend_verbatim(source ? source->text_shadow : std::nullopt, target.text_shadow,
                           animation::interpolate_text_shadow_into);
        blended.clip_path = blend_verbatim(source ? source->clip_path : std::nullopt,
                                           target.clip_path, animation::interpolate_clip_path_into);
        blended.background_image =
            blend_verbatim(source ? source->background_image : std::nullopt,
                           target.background_image, animation::interpolate_gradient_into);
        blended.background_size =
            blend_verbatim(source ? source->background_size : std::nullopt, target.background_size,
                           animation::interpolate_layer_length_list_into);
        blended.background_position = blend_verbatim(
            source ? source->background_position : std::nullopt, target.background_position,
            animation::interpolate_layer_length_list_into);
        blended.filter = target.filter;
        blended.backdrop_filter = target.backdrop_filter;
        blended.mask_image = target.mask_image;
        blended.background_repeat = target.background_repeat;
        result[node] = blended;
    }
}

} // namespace tessera::ui::frame
