// SPDX-License-Identifier: MIT
//
// Evaluates parsed transform-family values against a box (ADR-085 slice 5).

#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/ui/style/transform/transform.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace tessera::ui::style {
namespace {

using rendering::rhi::Mat3;

Mat3 matrix(float a, float b, float c, float d, float e, float f) {
    Mat3 result;
    result.m[0] = a;
    result.m[1] = c;
    result.m[2] = e;
    result.m[3] = b;
    result.m[4] = d;
    result.m[5] = f;
    return result;
}

float resolve_origin_component(const TransformOriginComponent& component, float reference) {
    switch (component.kind) {
    case TransformOriginComponent::Kind::Start:
        return 0.0f;
    case TransformOriginComponent::Kind::Center:
        return reference * 0.5f;
    case TransformOriginComponent::Kind::End:
        return reference;
    case TransformOriginComponent::Kind::Value:
        break;
    }
    return component.percent ? reference * component.value / 100.0f : component.value;
}

} // namespace

Mat3 compute_transform(const TransformValue* transform, const TransformOriginValue* origin,
                       const TranslateValue* translate, const RotateValue* rotate,
                       const ScaleValue* scale, float width, float height) {
    Mat3 list = Mat3::identity();
    if (transform != nullptr) {
        for (std::size_t i = 0; i < transform->count; ++i) {
            const TransformOp& op = transform->ops[i];
            Mat3 next = Mat3::identity();
            switch (op.kind) {
            case TransformOp::Kind::Translate: {
                const float x =
                    (op.percent_mask & 1u) != 0 ? width * op.args[0] / 100.0f : op.args[0];
                const float y =
                    (op.percent_mask & 2u) != 0 ? height * op.args[1] / 100.0f : op.args[1];
                next = Mat3::translation(x, y);
                break;
            }
            case TransformOp::Kind::Scale:
                next = Mat3::scale(op.args[0], op.args[1]);
                break;
            case TransformOp::Kind::Rotate:
                next = Mat3::rotation(op.args[0]);
                break;
            case TransformOp::Kind::Skew:
                next = matrix(1.0f, std::tan(op.args[1]), std::tan(op.args[0]), 1.0f, 0.0f, 0.0f);
                break;
            case TransformOp::Kind::Matrix:
                next =
                    matrix(op.args[0], op.args[1], op.args[2], op.args[3], op.args[4], op.args[5]);
                break;
            }
            list = list * next;
        }
    }
    Mat3 props = Mat3::identity();
    if (translate != nullptr) {
        const float x = translate->x_percent ? width * translate->x / 100.0f : translate->x;
        const float y = translate->y_percent ? height * translate->y / 100.0f : translate->y;
        props = props * Mat3::translation(x, y);
    }
    if (rotate != nullptr) {
        props = props * Mat3::rotation(rotate->radians);
    }
    if (scale != nullptr) {
        props = props * Mat3::scale(scale->x, scale->y);
    }
    float ox = width * 0.5f;
    float oy = height * 0.5f;
    if (origin != nullptr) {
        ox = resolve_origin_component(origin->x, width);
        oy = resolve_origin_component(origin->y, height);
    }
    return Mat3::translation(ox, oy) * (props * list) * Mat3::translation(-ox, -oy);
}

} // namespace tessera::ui::style
