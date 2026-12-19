// SPDX-License-Identifier: MIT
//
// Developer `::view-transition-*` pseudo style resolution for the GPU compositor
// (docs/specs/element-transitions-v1.md section 4.4, issue #1811). The controller's built-in
// pseudo tree supplies the animation values; the rules in the host's compiled sheet override
// opacity, transform, clip-path, z-index and group width/height during composition.

#include "tessera/app/host.hpp"
#include "tessera/app/view_transition_gpu.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/ui/animation/shared_element.hpp"
#include "tessera/ui/animation/view_transition.hpp"
#include "tessera/ui/animation_style/view_transition_pseudo_style.hpp"
#include "tessera/ui/paint/clip_path.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/transform/transform.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>

namespace tessera::app {
namespace {

std::string_view trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

bool parse_float(std::string_view text, float& out) {
    text = trim(text);
    if (text.empty()) {
        return false;
    }
    std::string copy(text);
    char* end = nullptr;
    const float value = std::strtof(copy.c_str(), &end);
    if (end == copy.c_str() || *end != '\0' || !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

bool parse_length_px(std::string_view text, float reference, float& out) {
    text = trim(text);
    if (text.empty()) {
        return false;
    }
    if (text.ends_with("%")) {
        float percent = 0.0f;
        if (!parse_float(text.substr(0, text.size() - 1), percent)) {
            return false;
        }
        out = reference * percent * 0.01f;
        return true;
    }
    if (text.ends_with("px")) {
        text.remove_suffix(2);
    }
    return parse_float(text, out);
}

int parse_int(std::string_view text, int fallback) {
    text = trim(text);
    if (text.empty()) {
        return fallback;
    }
    std::string copy(text);
    char* end = nullptr;
    const long value = std::strtol(copy.c_str(), &end, 10);
    if (end == copy.c_str() || *end != '\0') {
        return fallback;
    }
    return static_cast<int>(std::clamp(value, -100000L, 100000L));
}

} // namespace

ViewTransitionGpu::PseudoPaint ViewTransitionGpu::pseudo_paint(
    const ui::style::CompiledStyleSheet& sheet, ui::animation::ViewTransitionPseudoKind kind,
    std::string_view name, const ui::animation::ViewTransitionVars& vars, float logical_width,
    float logical_height, float window_logical_width, float window_logical_height,
    const ui::animation::ViewTransitionGroupVars* group_vars) {
    PseudoPaint paint;
    const ui::animation::ViewTransitionPseudoStyle resolved =
        ui::animation::compute_view_transition_pseudo_style(sheet, kind, name, vars, group_vars);
    if (!resolved.has_rule) {
        return paint;
    }
    const ui::style::ComputedStyle& style = resolved.style;
    if (const ui::style::StyleValue value = style.find("opacity"); value.has_value()) {
        float opacity = 1.0f;
        if (parse_float(*value, opacity)) {
            paint.opacity = std::clamp(opacity, 0.0f, 1.0f);
        }
    }
    if (const ui::style::StyleValue value = style.find("transform"); value.has_value()) {
        const std::optional<rendering::rhi::Mat3> matrix = ui::style::compute_transform(
            *value, "0 0", std::max(logical_width, 1.0f), std::max(logical_height, 1.0f));
        if (matrix.has_value() && std::isfinite(matrix->m[0]) && std::isfinite(matrix->m[4]) &&
            std::isfinite(matrix->m[2]) && std::isfinite(matrix->m[5])) {
            paint.scale_x = std::abs(matrix->m[0]) < 1.0e-4f ? 1.0f : matrix->m[0];
            paint.scale_y = std::abs(matrix->m[4]) < 1.0e-4f ? 1.0f : matrix->m[4];
            paint.translate_x = matrix->m[2];
            paint.translate_y = matrix->m[5];
        }
    }
    if (const ui::style::StyleValue value = style.find("z-index"); value.has_value()) {
        paint.has_z = true;
        paint.z_index = parse_int(*value, 0);
    }
    if (const ui::style::StyleValue value = style.find("width"); value.has_value()) {
        float width = 0.0f;
        if (parse_length_px(*value, logical_width, width) && width > 0.0f) {
            paint.width = width;
        }
    }
    if (const ui::style::StyleValue value = style.find("height"); value.has_value()) {
        float height = 0.0f;
        if (parse_length_px(*value, logical_height, height) && height > 0.0f) {
            paint.height = height;
        }
    }
    if (const ui::style::StyleValue value = style.find("clip-path"); value.has_value()) {
        const ui::paint::detail::ClipPathParse parsed = ui::paint::detail::parse_clip_path(
            *value, rendering::rhi::Rect{0.0f, 0.0f, std::max(window_logical_width, 1.0f),
                                         std::max(window_logical_height, 1.0f)});
        if (!parsed.invalid && !parsed.unsupported) {
            const ui::paint::detail::ClipShape& shape = parsed.shape;
            if (shape.kind == ui::paint::detail::ClipShape::Kind::Circle) {
                paint.has_clip = true;
                paint.clip_kind = ui::animation::ViewTransitionClipKind::Circle;
                paint.circle_x = shape.center_x;
                paint.circle_y = shape.center_y;
                paint.circle_r = shape.radius_x;
            } else if (shape.kind == ui::paint::detail::ClipShape::Kind::Inset) {
                paint.has_clip = true;
                paint.clip_kind = ui::animation::ViewTransitionClipKind::Inset;
                paint.inset_top = shape.inset_top;
                paint.inset_right = shape.inset_right;
                paint.inset_bottom = shape.inset_bottom;
                paint.inset_left = shape.inset_left;
            }
        }
    }
    return paint;
}

void ViewTransitionGpu::resolve_overrides() {
    overrides_.clear();
    if (host_ == nullptr) {
        return;
    }
    const ui::style::CompiledStyleSheet& sheet = host_->stylesheet();
    const float logical_width = std::max(host_->width(), 1.0f);
    const float logical_height = std::max(host_->height(), 1.0f);
    const auto& vars = host_->view_transitions().pseudo_tree().vars;
    overlay_ = pseudo_paint(sheet, ui::animation::ViewTransitionPseudoKind::Overlay, "", vars,
                            logical_width, logical_height, logical_width, logical_height);
    root_group_ = pseudo_paint(sheet, ui::animation::ViewTransitionPseudoKind::Group, "root", vars,
                               logical_width, logical_height, logical_width, logical_height);
    root_pair_ = pseudo_paint(sheet, ui::animation::ViewTransitionPseudoKind::ImagePair, "root",
                              vars, logical_width, logical_height, logical_width, logical_height);
    root_old_ = pseudo_paint(sheet, ui::animation::ViewTransitionPseudoKind::Old, "root", vars,
                             logical_width, logical_height, logical_width, logical_height);
    root_new_ = pseudo_paint(sheet, ui::animation::ViewTransitionPseudoKind::New, "root", vars,
                             logical_width, logical_height, logical_width, logical_height);
    const ui::animation::SharedElementPlan& plan = host_->view_transitions().shared_plan();
    overrides_.reserve(plan.groups.size());
    for (const ui::animation::SharedElementGroup& group : plan.groups) {
        GroupOverride entry;
        entry.name = group.name;
        const ui::animation::SharedElementRect box =
            group.has_new ? group.new_capture.rect : group.old_capture.rect;
        const float gx = std::max(box.width, 1.0f);
        const float gy = std::max(box.height, 1.0f);
        ui::animation::ViewTransitionGroupVars group_vars;
        if (group.has_old) {
            group_vars.from_x = group.old_capture.rect.x;
            group_vars.from_y = group.old_capture.rect.y;
            group_vars.from_w = group.old_capture.rect.width;
            group_vars.from_h = group.old_capture.rect.height;
        }
        if (group.has_new) {
            group_vars.to_x = group.new_capture.rect.x;
            group_vars.to_y = group.new_capture.rect.y;
            group_vars.to_w = group.new_capture.rect.width;
            group_vars.to_h = group.new_capture.rect.height;
        }
        entry.group =
            pseudo_paint(sheet, ui::animation::ViewTransitionPseudoKind::Group, entry.name, vars,
                         gx, gy, logical_width, logical_height, &group_vars);
        entry.image_pair = pseudo_paint(sheet, ui::animation::ViewTransitionPseudoKind::ImagePair,
                                        entry.name, vars, gx, gy, logical_width, logical_height);
        entry.old_image = pseudo_paint(sheet, ui::animation::ViewTransitionPseudoKind::Old,
                                       entry.name, vars, gx, gy, logical_width, logical_height);
        entry.new_image = pseudo_paint(sheet, ui::animation::ViewTransitionPseudoKind::New,
                                       entry.name, vars, gx, gy, logical_width, logical_height);
        overrides_.push_back(std::move(entry));
    }
}

} // namespace tessera::app
