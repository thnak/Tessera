// SPDX-License-Identifier: MIT

#include "tessera/ui/style/query/length_math.hpp"
#include "tessera/ui/style/query/viewport_units.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace tessera::ui::style {
namespace {

constexpr float kRootFontSize = 16.0f;

bool viewport_unit_axes(Unit unit, ViewportSize& size, ViewportAxis& axis) noexcept {
    if (unit < Unit::Vw || unit > Unit::Dvmax) {
        return false;
    }
    // `Unit` lists the viewport units as four sizes of four axes each.
    const auto offset = static_cast<unsigned>(unit) - static_cast<unsigned>(Unit::Vw);
    constexpr std::array<ViewportSize, 4> kSizes = {ViewportSize::Default, ViewportSize::Small,
                                                    ViewportSize::Large, ViewportSize::Dynamic};
    constexpr std::array<ViewportAxis, 4> kAxes = {ViewportAxis::Width, ViewportAxis::Height,
                                                   ViewportAxis::Min, ViewportAxis::Max};
    size = kSizes[offset / 4U];
    axis = kAxes[offset % 4U];
    return true;
}

static_assert(static_cast<unsigned>(Unit::Dvmax) - static_cast<unsigned>(Unit::Vw) == 15U);

} // namespace

std::optional<float> resolve_length_unit(Unit unit, float value, const LengthContext& context,
                                         LengthDependencies& used) noexcept {
    switch (unit) {
    case Unit::Px:
        return value;
    case Unit::Em:
        return value * context.font_size;
    case Unit::Rem:
        return value * kRootFontSize;
    case Unit::Pt:
        return value * 4.0f / 3.0f;
    case Unit::Cqw:
    case Unit::Cqi:
        used.container = true;
        if (!context.has_container) {
            return std::nullopt;
        }
        return context.container_width * value / 100.0f;
    case Unit::Cqh:
    case Unit::Cqb:
    case Unit::Cqmin:
    case Unit::Cqmax: {
        used.container = true;
        if (!context.has_container || !context.has_container_height) {
            return std::nullopt;
        }
        // Writing mode is horizontal-only in the engine, so the inline axis is width and the block
        // axis is height (docs/specs/stylesheet-v1.md).
        float extent = context.container_height;
        if (unit == Unit::Cqmin) {
            extent = std::min(context.container_width, context.container_height);
        } else if (unit == Unit::Cqmax) {
            extent = std::max(context.container_width, context.container_height);
        }
        return extent * value / 100.0f;
    }
    default:
        break;
    }
    ViewportSize size = ViewportSize::Default;
    ViewportAxis axis = ViewportAxis::Width;
    if (!viewport_unit_axes(unit, size, axis)) {
        return std::nullopt;
    }
    used.viewport = true;
    if (!context.has_viewport) {
        return std::nullopt;
    }
    ViewportUnits units;
    units.width = context.viewport_width;
    units.height = context.viewport_height;
    units.font_size = context.font_size;
    return static_cast<float>(resolve_viewport_length(ViewportLength{size, axis, value}, units));
}

std::optional<float> evaluate_length_math(const LengthMathValue& math, const LengthContext& context,
                                          LengthDependencies& used) noexcept {
    std::array<float, kMaxLengthMathStack> stack{};
    std::size_t depth = 0;
    // Every operand is read even after one fails, so `used` names every context the value needs.
    bool valid = true;
    for (const LengthMathOp& op : math.ops) {
        if (op.code == LengthMathOp::Code::Number || op.code == LengthMathOp::Code::Length ||
            op.code == LengthMathOp::Code::Percent) {
            if (depth >= stack.size()) {
                return std::nullopt;
            }
            float value = op.value;
            if (op.code == LengthMathOp::Code::Percent) {
                value = op.value * context.font_size / 100.0f;
            } else if (op.code == LengthMathOp::Code::Length) {
                const auto length = resolve_length_unit(op.unit, op.value, context, used);
                valid = valid && length.has_value();
                value = length.value_or(0.0f);
            }
            stack[depth++] = value;
            continue;
        }
        const bool list = op.code == LengthMathOp::Code::Min || op.code == LengthMathOp::Code::Max;
        std::size_t taken = list ? op.count : 2;
        if (op.code == LengthMathOp::Code::Clamp) {
            taken = 3;
        }
        if (taken == 0 || taken > depth) {
            return std::nullopt;
        }
        const std::size_t first = depth - taken;
        float out = stack[first];
        if (op.code == LengthMathOp::Code::Clamp) {
            out = std::max(stack[first], std::min(stack[first + 1], stack[first + 2]));
        } else {
            for (std::size_t i = first + 1; i < depth; ++i) {
                switch (op.code) {
                case LengthMathOp::Code::Add:
                    out += stack[i];
                    break;
                case LengthMathOp::Code::Sub:
                    out -= stack[i];
                    break;
                case LengthMathOp::Code::Mul:
                    out *= stack[i];
                    break;
                case LengthMathOp::Code::Div:
                    out /= stack[i];
                    break;
                case LengthMathOp::Code::Min:
                    out = std::min(out, stack[i]);
                    break;
                default:
                    out = std::max(out, stack[i]);
                    break;
                }
            }
        }
        depth = first;
        stack[depth++] = out;
    }
    if (!valid || depth != 1 || !std::isfinite(stack[0])) {
        return std::nullopt;
    }
    return stack[0];
}

} // namespace tessera::ui::style
