// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/types.hpp"

#include <cstdint>

namespace tessera::rendering::rhi {

// Bytes per index of `type`: the stride `bind_index_buffer` validates a buffer against (RHI 1.28,
// rule 3). UInt32 needs Draw3dCapabilities::uint32_indices.
[[nodiscard]] constexpr std::uint32_t index_type_bytes(IndexType type) noexcept {
    return type == IndexType::UInt32 ? 4U : 2U;
}

// Whether a pipeline's depth state may draw into a pass (RHI 1.28, rule 2): a pipeline that tests
// or writes depth needs a pass target with depth; a pipeline without depth may draw into a
// depth target (it neither tests nor writes). Backends throw std::invalid_argument when false.
[[nodiscard]] constexpr bool depth_state_fits_pass(const DepthState& depth,
                                                   bool target_has_depth) noexcept {
    return target_has_depth || (!depth.test && !depth.write);
}

// Whether a draw fits the bound index buffer (RHI 1.28, rule 3): `first_index + index_count`
// within the element count, in 64-bit so neither term can wrap.
[[nodiscard]] constexpr bool indexed_draw_fits(std::uint32_t index_count,
                                               std::uint32_t first_index,
                                               std::size_t buffer_elements) noexcept {
    return static_cast<std::uint64_t>(first_index) + index_count <= buffer_elements;
}

// The signed vertex base `draw_indexed` adds to every index: `vertex_offset` may lower the base
// but never below vertex 0, so the smallest index the buffer can name must still be >= 0
// (rule 3). `min_index` is that smallest index.
[[nodiscard]] constexpr bool valid_vertex_offset(std::int64_t vertex_offset,
                                                 std::uint32_t min_index) noexcept {
    return vertex_offset >= -static_cast<std::int64_t>(min_index);
}

} // namespace tessera::rendering::rhi
