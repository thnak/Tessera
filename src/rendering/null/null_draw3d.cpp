// SPDX-License-Identifier: MIT
//
// The null backend's indexed-draw commands (RHI 1.28, ADR-099 section 4.3). Split out of
// null_device.cpp, which is at the 500-line hard limit: the bind and the draw are one
// responsibility (validate the request the way a real backend does - rules 1 to 5 - then record
// it), and the rest of that file is resource creation and the other commands.

#include "null_resources.hpp"
#include "tessera/rendering/null/null_device.hpp"

#include <cstring>
#include <stdexcept>

namespace tessera::rendering::null {
namespace {

[[noreturn]] void no_draw3d(const char* what) {
    throw std::runtime_error(std::string(what) +
                             ": this backend has no draw 3D "
                             "(draw3d_capabilities() is all false)");
}

// The smallest index a bound index buffer holds, read from its bytes at bind time: the null
// backend executes no shader, so the bytes are whatever the test wrote (as with the indirect
// dispatch counts). A draw's vertex_offset may not address below vertex 0 (rule 3).
std::uint32_t smallest_index(const NullBuffer& buffer, rhi::IndexType type) {
    const std::size_t stride = rhi::index_type_bytes(type);
    const std::size_t count = buffer.size() / stride;
    std::uint32_t smallest = 0;
    bool seen = false;
    std::vector<std::uint8_t> bytes(buffer.size());
    buffer.read(bytes.data(), bytes.size(), 0);
    for (std::size_t i = 0; i < count; ++i) {
        std::uint32_t value = 0;
        std::memcpy(&value, bytes.data() + i * stride, stride);
        if (!seen || value < smallest) {
            smallest = value;
            seen = true;
        }
    }
    return smallest;
}

} // namespace

void NullCommandList::bind_index_buffer(const rhi::Buffer& buffer, rhi::IndexType type) {
    if (!draw3d_enabled_) {
        no_draw3d("bind_index_buffer");
    }
    const auto* concrete = dynamic_cast<const NullBuffer*>(&buffer);
    if (concrete == nullptr) {
        throw std::invalid_argument(
            "bind_index_buffer: the buffer belongs to another backend");
    }
    if (concrete->usage() != rhi::BufferUsage::Index) {
        throw std::invalid_argument(
            "bind_index_buffer: the buffer must have BufferUsage::Index");
    }
    const std::size_t stride = rhi::index_type_bytes(type);
    if (concrete->size() % stride != 0) {
        throw std::invalid_argument(
            "bind_index_buffer: the buffer size is not a multiple of the index size");
    }
    index_type_ = type;
    index_elements_ = concrete->size() / stride;
    index_min_ = smallest_index(*concrete, type);
    index_buffer_bound_ = true;
    ++stats_.index_buffer_binds;
    stats_.command_order.push_back(NullCommandKind::BindIndexBuffer);
}

void NullCommandList::draw_indexed(std::uint32_t index_count, std::uint32_t first_index,
                                   std::int32_t vertex_offset) {
    if (!draw3d_enabled_) {
        no_draw3d("draw_indexed");
    }
    if (!index_buffer_bound_) {
        throw std::invalid_argument("draw_indexed: no index buffer is bound");
    }
    if (!vertex_buffer_bound_) {
        throw std::invalid_argument("draw_indexed: no vertex buffer is bound");
    }
    if (current_pipeline_ == nullptr) {
        throw std::logic_error("draw_indexed: no pipeline is bound");
    }
    if (!rhi::indexed_draw_fits(index_count, first_index, index_elements_)) {
        throw std::invalid_argument(
            "draw_indexed: index_count past the bound index buffer");
    }
    if (!rhi::valid_vertex_offset(vertex_offset, index_min_)) {
        throw std::invalid_argument("draw_indexed: vertex_offset addresses below vertex 0");
    }
    if (current_pipeline_->topology() == rhi::PrimitiveTopology::LineList &&
        index_count % 2U != 0U) {
        throw std::invalid_argument("draw_indexed: a LineList draw needs an even index count");
    }
    if (!rhi::depth_state_fits_pass(current_pipeline_->depth_state(), pass_has_depth_)) {
        throw std::invalid_argument(
            "draw_indexed: the bound pipeline tests or writes depth but the pass target "
            "has none");
    }
    ++stats_.indexed_draws;
    stats_.command_order.push_back(NullCommandKind::DrawIndexed);
    stats_.indexed_draw_records.push_back(NullIndexedDrawRecord{index_count, first_index,
                                                                vertex_offset,
                                                                current_pipeline_->topology(),
                                                                current_pipeline_->depth_state(),
                                                                pass_has_depth_});
}

} // namespace tessera::rendering::null
