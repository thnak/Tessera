// SPDX-License-Identifier: MIT
//
// Draw-3D state mappings (RHI 1.28, ADR-099 slice 3), split out of vulkan_internal.hpp because
// that header is at its size baseline: the depth-compare op, the cull/front-face pair and the
// primitive topology each map one RHI enumerator to one Vulkan enumerator, with no other logic.

#pragma once

#include "tessera/rendering/rhi/types.hpp"

#include <volk.h>

namespace tessera::rendering::vulkan {

// An exhaustive switch with no `default:` so a future CompareOp enumerator is a compile error
// here, not a silent map to a wrong comparison; the trailing return is unreachable and keeps
// -Wreturn-type quiet on the same lanes -Wall covers.
[[nodiscard]] inline VkCompareOp to_vk_compare_op(rhi::CompareOp compare) {
    switch (compare) {
    case rhi::CompareOp::Less:
        return VK_COMPARE_OP_LESS;
    case rhi::CompareOp::LessEqual:
        return VK_COMPARE_OP_LESS_OR_EQUAL;
    case rhi::CompareOp::Greater:
        return VK_COMPARE_OP_GREATER;
    case rhi::CompareOp::GreaterEqual:
        return VK_COMPARE_OP_GREATER_OR_EQUAL;
    case rhi::CompareOp::Always:
        return VK_COMPARE_OP_ALWAYS;
    }
    return VK_COMPARE_OP_LESS;
}

// The cull mode: a two-way answer (cull the named side, or nothing), so the `default:` arm is
// CullMode::None - tested by fall-through rather than by name because Xlib's `None` macro would
// swallow the enumerator on Linux hosts (the slice-2 trap, types.hpp).
[[nodiscard]] inline VkCullModeFlags to_vk_cull_mode(rhi::CullMode cull) {
    switch (cull) {
    case rhi::CullMode::Back:
        return VK_CULL_MODE_BACK_BIT;
    case rhi::CullMode::Front:
        return VK_CULL_MODE_FRONT_BIT;
    default:
        return VK_CULL_MODE_NONE;
    }
}

[[nodiscard]] inline VkFrontFace to_vk_front_face(rhi::FrontFace front_face) {
    switch (front_face) {
    case rhi::FrontFace::CounterClockwise:
        return VK_FRONT_FACE_COUNTER_CLOCKWISE;
    case rhi::FrontFace::Clockwise:
        return VK_FRONT_FACE_CLOCKWISE;
    }
    return VK_FRONT_FACE_COUNTER_CLOCKWISE;
}

// The two in-contract topologies (RHI 1.28). Anything else is refused at pipeline creation, so
// this mapping never sees it.
[[nodiscard]] inline VkPrimitiveTopology to_vk_topology(rhi::PrimitiveTopology topology) {
    switch (topology) {
    case rhi::PrimitiveTopology::TriangleList:
        return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    case rhi::PrimitiveTopology::LineList:
        return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    }
    return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
}

} // namespace tessera::rendering::vulkan
