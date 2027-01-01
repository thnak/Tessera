// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"

#include <limits>

// How a scene node sits among its siblings beyond its box: the local transform that acts around the
// box origin (animation, rotation, scale) and the stacking index (CSS `z-index`, `auto` = 0)
// (docs/architecture/god-type-audit-v1.md section 3.1). 56 bytes, kept off the node's first cache
// line because most nodes have neither; `NodeHints` carries the two bits that say when they matter.
//
// The type stores and compares. Both setters return whether the value changed, and the owner marks
// Paint|Render: a placement change moves pixels but never the layout.
namespace tessera::ui {

class NodePlacement {
public:
    [[nodiscard]] const rendering::rhi::Mat3& transform() const noexcept {
        return transform_;
    }
    // Returns true when the matrix changed.
    bool set_transform(const rendering::rhi::Mat3& value) noexcept {
        if (same(transform_, value)) {
            return false;
        }
        transform_ = value;
        return true;
    }
    [[nodiscard]] bool transform_is_identity() const noexcept {
        return same(transform_, rendering::rhi::Mat3::identity());
    }
    // True when the matrix maps a point by a plain translation (m[2], m[5]): the affine part is the
    // identity, so a hit test can subtract instead of inverting a matrix.
    [[nodiscard]] bool is_translation_only() const noexcept {
        return transform_.m[0] == 1.0f && transform_.m[1] == 0.0f && transform_.m[3] == 0.0f &&
               transform_.m[4] == 1.0f;
    }

    // Horizontal `position: sticky` (`sticky.cpp`): the `left`/`right` thresholds in px (NaN is
    // `auto`), the box x layout gave the node, and the shift added to it while a scroller holds it.
    [[nodiscard]] bool sticky_x() const noexcept {
        return sticky_left_ == sticky_left_ || sticky_right_ == sticky_right_;
    }
    [[nodiscard]] float sticky_left() const noexcept {
        return sticky_left_;
    }
    [[nodiscard]] float sticky_right() const noexcept {
        return sticky_right_;
    }
    bool set_sticky_insets(float left, float right) noexcept {
        if (same_inset(sticky_left_, left) && same_inset(sticky_right_, right)) {
            return false;
        }
        sticky_left_ = left;
        sticky_right_ = right;
        return true;
    }
    [[nodiscard]] float sticky_flow_x() const noexcept {
        return sticky_flow_x_;
    }
    [[nodiscard]] float sticky_shift() const noexcept {
        return sticky_shift_;
    }
    void set_sticky_position(float flow_x, float shift) noexcept {
        sticky_flow_x_ = flow_x;
        sticky_shift_ = shift;
    }

    // Lower values paint first and hit last; equal values keep child order. Visual only.
    [[nodiscard]] int z_index() const noexcept {
        return z_index_;
    }
    bool set_z_index(int value) noexcept {
        if (z_index_ == value) {
            return false;
        }
        z_index_ = value;
        return true;
    }

private:
    [[nodiscard]] static bool same_inset(float lhs, float rhs) noexcept {
        return lhs == rhs || (lhs != lhs && rhs != rhs);
    }
    [[nodiscard]] static bool same(const rendering::rhi::Mat3& lhs,
                                   const rendering::rhi::Mat3& rhs) noexcept {
        for (int i = 0; i < 9; ++i) {
            if (lhs.m[i] != rhs.m[i]) {
                return false;
            }
        }
        return true;
    }

    rendering::rhi::Mat3 transform_;
    int z_index_ = 0;
    float sticky_left_ = std::numeric_limits<float>::quiet_NaN();
    float sticky_right_ = std::numeric_limits<float>::quiet_NaN();
    float sticky_flow_x_ = 0.0f;
    float sticky_shift_ = 0.0f;
};

static_assert(sizeof(NodePlacement) == 56,
              "NodePlacement is a 36-byte matrix, an int and four sticky floats");

} // namespace tessera::ui
