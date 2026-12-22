// SPDX-License-Identifier: MIT
//
// The null backend's 2D command recording (render passes, binds, copies, submission). Split out
// of `null_device.cpp`, which is at its size limit: that file is resource creation and the device,
// this one is recording. The indexed-draw commands live in `null_draw3d.cpp` for the same reason.

#include "null_resources.hpp"
#include "null_targets.hpp"
#include "tessera/rendering/null/null_device.hpp"

#include <algorithm>
#include <stdexcept>
#include <vector>

namespace tessera::rendering::null {
namespace {

// Half-open integer region inside `extent`. A zero or negative size is invalid, not a no-op: the
// RHI reports caller bugs instead of clipping silently.
bool region_fits(const rhi::Scissor& region, rhi::Extent2D extent) {
    if (region.x < 0 || region.y < 0 || region.width == 0 || region.height == 0) {
        return false;
    }
    return static_cast<std::uint64_t>(region.x) + region.width <= extent.width &&
           static_cast<std::uint64_t>(region.y) + region.height <= extent.height;
}

bool offset_region_fits(rhi::Offset2D offset, const rhi::Scissor& region, rhi::Extent2D extent) {
    if (offset.x < 0 || offset.y < 0) {
        return false;
    }
    return static_cast<std::uint64_t>(offset.x) + region.width <= extent.width &&
           static_cast<std::uint64_t>(offset.y) + region.height <= extent.height;
}

} // namespace

void NullCommandList::begin_render_pass(const rhi::RenderTarget& target,
                                        const rhi::RenderTargetDesc& desc) {
    if (in_pass_) {
        throw std::logic_error("null begin_render_pass: the previous render pass is still active");
    }
    if (desc.sample_count != target.sample_count()) {
        throw std::invalid_argument(
            "null begin_render_pass: descriptor sample count does not match the target");
    }
    ++stats_.begin_render_passes;
    stats_.command_order.push_back(NullCommandKind::BeginRenderPass);
    stats_.last_render_pass_sample_count = target.sample_count();
    pass_sample_count_ = target.sample_count();
    // Rule 5: depth is transient. LoadOp::Load has nothing to load (never sampled, never stored),
    // and a depth pass must clear. Recorded beside the target's has_depth for the structural test.
    pass_has_depth_ = target.has_depth();
    stats_.last_pass_has_depth = pass_has_depth_;
    if (pass_has_depth_ && desc.load_op == rhi::LoadOp::Load) {
        throw std::invalid_argument(
            "null begin_render_pass: LoadOp::Load is not valid for a depth attachment");
    }
    current_target_ = &target;
    in_pass_ = true;
    scissor_ = rhi::Scissor{0, 0, desc.extent.width, desc.extent.height};
}

void NullCommandList::end_render_pass() {
    ++stats_.end_render_passes;
    stats_.command_order.push_back(NullCommandKind::EndRenderPass);
    if (current_target_ != nullptr) {
        mark_target_content(*current_target_);
        current_target_ = nullptr;
    }
    in_pass_ = false;
}

void NullCommandList::bind_pipeline(const rhi::Pipeline& pipeline) {
    if (in_pass_ && pipeline.sample_count() != pass_sample_count_) {
        throw std::invalid_argument(
            "null bind_pipeline: pipeline sample count does not match the render target");
    }
    // The null backend's own pipeline type carries the layout facts a later bind needs (RHI 1.12).
    // A pipeline from another backend is a contract violation the RHI docs call out; the cast is
    // unchecked in release builds like every other backend's.
    current_pipeline_ = dynamic_cast<const NullPipeline*>(&pipeline);
    ++stats_.pipeline_binds;
    stats_.command_order.push_back(NullCommandKind::BindPipeline);
}

void NullCommandList::bind_vertex_buffer(const rhi::Buffer&) {
    ++stats_.vertex_buffer_binds;
    vertex_buffer_bound_ = true;
}

void NullCommandList::bind_texture(std::uint32_t, const rhi::Texture&) {
    ++stats_.texture_binds;
    stats_.command_order.push_back(NullCommandKind::BindTexture);
}

void NullCommandList::use_external_texture(const rhi::ExternalTexture& texture) {
    if (!external_enabled_) {
        ++stats_.external_texture_refusals;
        throw std::runtime_error("use_external_texture: this device has no external textures "
                                 "(external_texture_caps() is empty)");
    }
    if (submitted_) {
        throw std::logic_error("use_external_texture: the command list was already submitted");
    }
    auto& used = stats_.external_textures_used;
    if (std::ranges::find(used, &texture) != used.end()) {
        return;
    }
    if (used.size() == rhi::kMaxExternalTexturesPerList) {
        throw std::runtime_error("use_external_texture: more than 16 external textures in one "
                                 "command list");
    }
    used.push_back(&texture);
}

void NullCommandList::bind_external_texture(std::uint32_t slot,
                                            const rhi::ExternalTexture& texture) {
    // Validating-backend parity (RHI 1.35): a list from a device without the capability refuses the
    // call exactly as a backend without the extensions does, and every refusal is counted so a
    // structural test can prove the path was taken.
    if (!external_enabled_) {
        ++stats_.external_texture_refusals;
        throw std::runtime_error("bind_external_texture: this device has no external textures "
                                 "(external_texture_caps() is empty)");
    }
    if (current_pipeline_ == nullptr) {
        ++stats_.external_texture_refusals;
        throw std::logic_error("null bind_external_texture: missing pipeline");
    }
    if (slot != 0) {
        ++stats_.external_texture_refusals;
        throw std::invalid_argument(
            "null bind_external_texture: the layout declares the sampled image at slot 0 only");
    }
    const auto* external = dynamic_cast<const NullExternalTexture*>(&texture);
    if (external == nullptr) {
        ++stats_.external_texture_refusals;
        throw std::invalid_argument(
            "null bind_external_texture: not an external texture imported by this backend");
    }
    if ((external->format() == rhi::ExternalTextureFormat::Nv12) !=
        current_pipeline_->samples_nv12()) {
        ++stats_.external_texture_refusals;
        throw std::logic_error("null bind_external_texture: an NV12 texture and a pipeline created "
                               "with nv12_sampled need each other");
    }
    use_external_texture(texture);
    ++stats_.external_texture_binds;
    stats_.external_texture_records.push_back(
        NullExternalTextureBind{slot, external->extent(), external->format(), external->color()});
    stats_.command_order.push_back(NullCommandKind::BindExternalTexture);
}

void NullCommandList::bind_texture_array(std::uint32_t,
                                         const std::vector<const rhi::Texture*>& textures) {
    // An empty array is a no-op on every backend, so a caller that resolves no textures this batch
    // does not have to special-case the call (RHI 1.7, issue #480 part 2).
    if (textures.empty()) {
        return;
    }
    // Validating-backend parity: the null device reports no texture array, so this is the same
    // misuse the Vulkan backend rejects. A structural test on the null backend stays meaningful
    // only if the fallback contract is enforced here too.
    throw std::runtime_error("bind_texture_array: this device has no texture array");
}

void NullCommandList::bind_sampled_target(std::uint32_t slot, const rhi::RenderTarget& target) {
    // Validating-backend parity: the same misuse the Vulkan and WebGPU backends reject, so a
    // structural test on the null backend stays meaningful.
    if (in_pass_) {
        throw std::logic_error("null bind_sampled_target: render pass is still active");
    }
    if (target.presentable()) {
        throw std::invalid_argument("null bind_sampled_target: a swapchain image is not samplable");
    }
    const NullRenderTarget* concrete = as_null_target(target);
    if (concrete == nullptr || !concrete->content_initialized()) {
        throw std::invalid_argument("null bind_sampled_target: the target has no rendered content");
    }
    ++stats_.sampled_target_binds;
    stats_.command_order.push_back(NullCommandKind::BindSampledTarget);
    stats_.sampled_targets.push_back(NullSampledTargetBind{slot, target.extent(), target.format(),
                                                           target.sample_count(), target.filter(),
                                                           target.address()});
}

void NullCommandList::set_viewport(const rhi::Viewport&) {}
void NullCommandList::set_scissor(const rhi::Scissor& scissor) {
    scissor_ = scissor;
    ++stats_.scissor_changes;
}

void NullCommandList::push_constants(const void*, std::size_t) {}

void NullCommandList::draw(std::uint32_t vertex_count, std::uint32_t first_vertex) {
    ++stats_.draws;
    stats_.vertices += vertex_count;
    stats_.command_order.push_back(NullCommandKind::Draw);
    stats_.draw_records.push_back(NullDrawRecord{scissor_, vertex_count, first_vertex});
}

void NullCommandList::copy_target_to_buffer(const rhi::RenderTarget&, rhi::Buffer&) {}

void NullCommandList::copy_target_region(const rhi::RenderTarget& source,
                                         const rhi::Scissor& source_region,
                                         const rhi::RenderTarget& destination,
                                         rhi::Offset2D destination_offset) {
    // Validating-backend parity: the null backend rejects the same misuse the Vulkan and WebGPU
    // backends do, so structural tests on it stay meaningful.
    if (in_pass_) {
        throw std::logic_error("null copy_target_region: render pass is still active");
    }
    if (&source == &destination) {
        throw std::invalid_argument(
            "null copy_target_region: source and destination must be different targets");
    }
    if (source.sample_count() != 1 || destination.sample_count() != 1) {
        throw std::invalid_argument(
            "null copy_target_region: multisampled targets are not supported");
    }
    if (source.presentable() && destination.presentable()) {
        throw std::invalid_argument(
            "null copy_target_region: a swapchain image is not a copy source");
    }
    // RHI 1.25 (ADR-083): a presentable destination is the frame target composite and a
    // presentable source its retention canary; both are recorded like any other copy (the null
    // swapchain exposes no images, so only a test target that reports presentable reaches here).
    if (source.format() != destination.format()) {
        throw std::invalid_argument(
            "null copy_target_region: source and destination formats differ");
    }
    if (!region_fits(source_region, source.extent())) {
        throw std::invalid_argument("null copy_target_region: source region exceeds the target");
    }
    if (!offset_region_fits(destination_offset, source_region, destination.extent())) {
        throw std::invalid_argument(
            "null copy_target_region: destination offset plus region exceeds the target");
    }
    ++stats_.region_copies;
    stats_.command_order.push_back(NullCommandKind::CopyTargetRegion);
    stats_.target_region_copies.push_back(NullTargetRegionCopy{
        source_region, destination_offset, source.extent(), destination.extent()});
    mark_target_content(destination);
}

void NullCommandList::blit_target(const rhi::RenderTarget& source,
                                  const rhi::RenderTarget& destination, rhi::Filter) {
    if (source.sample_count() != 1 || destination.sample_count() != 1) {
        throw std::invalid_argument("null blit_target: multisampled targets are not supported");
    }
    ++stats_.blits;
    stats_.command_order.push_back(NullCommandKind::Blit);
    mark_target_content(destination);
}

void NullCommandList::copy_buffer_to_texture(const rhi::Buffer& source, rhi::Texture& destination,
                                             const rhi::BufferTextureCopy& copy) {
    // Validating-backend parity: the same refusals the Vulkan backend makes, in the same order.
    if (in_pass_) {
        throw std::logic_error("null copy_buffer_to_texture: render pass is still active");
    }
    const auto* buffer = dynamic_cast<const NullBuffer*>(&source);
    auto* texture = dynamic_cast<NullTexture*>(&destination);
    if (buffer == nullptr || texture == nullptr) {
        throw std::invalid_argument(
            "null copy_buffer_to_texture: the buffer or the texture belongs to another backend");
    }
    if (buffer->usage() != rhi::BufferUsage::Staging &&
        buffer->usage() != rhi::BufferUsage::Storage) {
        throw std::invalid_argument(
            "null copy_buffer_to_texture: the source must be a Staging or Storage buffer");
    }
    if (texture->sample_count() != 1) {
        throw std::invalid_argument(
            "null copy_buffer_to_texture: multisampled textures cannot be copied into");
    }
    if (texture->levels() != 1) {
        throw std::invalid_argument(
            "null copy_buffer_to_texture: mipmapped textures are immutable");
    }
    const std::size_t pitch = rhi::checked_buffer_texture_copy(texture->extent(), texture->format(),
                                                               copy, buffer->size());
    if (copy.region.empty()) {
        return;
    }
    // Repack the rows into a tight rectangle, then write it as a region write.
    const std::size_t row_bytes =
        static_cast<std::size_t>(copy.region.width) * rhi::texture_format_bytes(texture->format());
    std::vector<std::uint8_t> rows(row_bytes * copy.region.height);
    for (std::uint32_t row = 0; row < copy.region.height; ++row) {
        buffer->read(rows.data() + static_cast<std::size_t>(row) * row_bytes, row_bytes,
                     copy.buffer_offset + static_cast<std::size_t>(row) * pitch);
    }
    texture->write_region(copy.region, rows.data(), 0);
    stats_.command_order.push_back(NullCommandKind::CopyBufferToTexture);
    stats_.buffer_texture_copies.push_back(
        NullBufferTextureCopy{copy.region, copy.buffer_offset, pitch, buffer->size(),
                              buffer->usage(), texture->extent(), texture->format()});
}

void NullCommandList::transition_resources(
    std::span<const rhi::ResourceStateTransition> transitions) {
    if (in_pass_) {
        throw std::logic_error("null transition_resources: render pass is still active");
    }
    if (transitions.empty()) {
        return;
    }
    for (const rhi::ResourceStateTransition& transition : transitions) {
        rhi::validate_resource_state_transition(
            transition, transition.target != nullptr ? transition.target->presentable() : false);
    }
    ++stats_.transition_calls;
    stats_.command_order.push_back(NullCommandKind::TransitionResources);
    for (const rhi::ResourceStateTransition& transition : transitions) {
        ++stats_.transitions;
        stats_.resource_state_transitions.push_back(
            NullResourceStateTransition{transition.target, transition.texture, transition.buffer,
                                        transition.before, transition.after, transition.external});
        if (transition.external != nullptr) {
            use_external_texture(*transition.external);
        }
    }
}

void NullCommandList::submit() {
    stats_.command_order.push_back(NullCommandKind::Submit);
    submitted_ = true;
}

// The null backend has no GPU, so asynchronous submission completes immediately.
void NullCommandList::submit_async() {
    stats_.command_order.push_back(NullCommandKind::Submit);
    submitted_ = true;
}

bool NullCommandList::is_complete() const {
    return submitted_;
}

bool NullCommandList::wait(std::uint64_t) {
    return submitted_;
}

} // namespace tessera::rendering::null
