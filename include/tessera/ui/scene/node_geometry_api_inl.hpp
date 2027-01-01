// SPDX-License-Identifier: MIT

#pragma once

// Inline half of `NodeGeometryApi`. Included only by `node.hpp`, after `Node` is complete. Do not
// include this file directly.

namespace tessera::ui {

inline Node& NodeGeometryApi::node() noexcept {
    return static_cast<Node&>(*this);
}
inline const Node& NodeGeometryApi::node() const noexcept {
    return static_cast<const Node&>(*this);
}

inline const rhi::Rect& NodeGeometryApi::bounds() const {
    return node().bounds_;
}
inline rhi::Mat3 NodeGeometryApi::transform() const {
    const Node& self = node();
    return self.hints_.has_transform() ? self.peek<NodePlacement>().transform()
                                       : rhi::Mat3::identity();
}
inline bool NodeGeometryApi::has_transform() const {
    return node().hints_.has_transform();
}
inline int NodeGeometryApi::z_index() const {
    const Node& self = node();
    return self.hints_.has_z_index() ? self.peek<NodePlacement>().z_index() : 0;
}
inline bool NodeGeometryApi::has_z_index() const {
    return node().hints_.has_z_index();
}

inline bool NodeGeometryApi::sticky() const {
    const auto& self = node();
    return self.hints_.has_z_index() && self.peek<NodePlacement>().sticky();
}

inline float NodeGeometryApi::sticky_shift_x() const {
    return sticky() ? node().peek<NodePlacement>().sticky_shift_x() : 0.0f;
}

inline float NodeGeometryApi::sticky_shift_y() const {
    return sticky() ? node().peek<NodePlacement>().sticky_shift_y() : 0.0f;
}
inline PaintOutsets NodeGeometryApi::paint_outsets() const {
    return node().peek<NodeDecor>().paint.outsets();
}
inline float NodeGeometryApi::glass_blur_sigma() const {
    return node().peek<NodeDecor>().paint.glass_blur_sigma();
}
inline bool NodeGeometryApi::glass_subtree() const {
    return node().hints_.glass_subtree();
}
inline float NodeGeometryApi::filter_reach() const {
    return node().peek<NodeDecor>().paint.filter_reach();
}
inline bool NodeGeometryApi::filter_subtree() const {
    return node().hints_.filter_subtree();
}
inline rendering::gpu::LayerBlendMode NodeGeometryApi::blend_mode() const {
    return node().peek<NodeDecor>().blend_mode;
}
inline bool NodeGeometryApi::blend_subtree() const {
    return node().peek<NodeDecor>().blend_subtree;
}
inline bool NodeGeometryApi::text_fits_box() const {
    return node().hints_.text_fits_box();
}
inline float NodeGeometryApi::used_content_width() const {
    return node().parts_->identity().used_content_width;
}
inline float NodeGeometryApi::used_content_height() const {
    return node().parts_->identity().used_content_height;
}
inline float NodeGeometryApi::used_content_left() const {
    return node().parts_->identity().used_content_left;
}
inline float NodeGeometryApi::used_content_top() const {
    return node().parts_->identity().used_content_top;
}

} // namespace tessera::ui
