// SPDX-License-Identifier: MIT

#include "keyframe_text.hpp"
#include "svg_paint_sample.hpp"
#include "tessera/foundation/value/property_id.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::frame {
namespace {

std::optional<std::string> blend_text(const std::optional<std::string>& from,
                                      const std::optional<std::string>& to,
                                      std::string_view property, double fraction) {
    if (!to) {
        return std::nullopt;
    }
    if (!from || *from == *to) {
        return to;
    }
    std::string mixed;
    animation::interpolate_keyframe_value_into(mixed, property, *from, *to, fraction, nullptr);
    return mixed;
}

} // namespace

std::shared_ptr<const SvgPaintSample>
capture_svg_paint(const std::vector<style::Declaration>& declarations) {
    SvgPaintSample svg;
    for (const style::Declaration& declaration : declarations) {
        switch (style::property_id(declaration.property)) {
        case style::PropertyId::Fill:
            svg.fill = declaration.value;
            break;
        case style::PropertyId::Stroke:
            svg.stroke = declaration.value;
            break;
        case style::PropertyId::StrokeDashoffset:
            svg.stroke_dashoffset = declaration.value;
            break;
        case style::PropertyId::StrokeDasharray:
            svg.stroke_dasharray = declaration.value;
            break;
        case style::PropertyId::D:
            svg.d = declaration.value;
            break;
        default:
            break;
        }
    }
    if (svg.empty()) {
        return nullptr;
    }
    return std::make_shared<const SvgPaintSample>(std::move(svg));
}

std::shared_ptr<const SvgPaintSample>
blend_svg_paint(const SvgPaintSample* source, const std::shared_ptr<const SvgPaintSample>& target,
                double fraction) {
    if (!target) {
        return nullptr;
    }
    SvgPaintSample out;
    out.fill = blend_text(source ? source->fill : std::nullopt, target->fill, "fill", fraction);
    out.stroke =
        blend_text(source ? source->stroke : std::nullopt, target->stroke, "stroke", fraction);
    out.stroke_dashoffset = blend_text(source ? source->stroke_dashoffset : std::nullopt,
                                       target->stroke_dashoffset, "stroke-dashoffset", fraction);
    out.stroke_dasharray = blend_text(source ? source->stroke_dasharray : std::nullopt,
                                      target->stroke_dasharray, "stroke-dasharray", fraction);
    out.d = blend_text(source ? source->d : std::nullopt, target->d, "d", fraction);
    return std::make_shared<const SvgPaintSample>(std::move(out));
}

} // namespace tessera::ui::frame
