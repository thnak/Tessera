// SPDX-License-Identifier: MIT

#include "vulkan_internal.hpp"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace tessera::rendering::vulkan {

VulkanCommandList::~VulkanCommandList() {
    // A list dropped while the GPU still runs it must not free its pool; the device keeps it in
    // flight and recycles it once the fence signals. After a loss the device drops or destroys the
    // resources itself.
    owner_.release_command_resources(resources_, submitted_ && !is_complete());
    owner_.resource_destroyed();
}

bool VulkanCommandList::usable() const {
    return owner_.usable_epoch(epoch_);
}

void VulkanCommandList::require_usable(const char* what) const {
    if (!usable()) {
        throw std::runtime_error(std::string(what) +
                                 ": command list belongs to a lost device generation");
    }
}

void VulkanCommandList::begin_render_pass(const rhi::RenderTarget& target,
                                          const rhi::RenderTargetDesc& desc) {
    require_usable("begin_render_pass");
    if (render_pass_active_) {
        throw std::runtime_error("begin_render_pass: the previous render pass is still active");
    }
    const auto* vulkan_target = &vulkan_cast<const VulkanRenderTarget>(target);
    if (sampled_target_ == vulkan_target) {
        throw std::invalid_argument(
            "begin_render_pass: the target is bound as a sampled texture; a target cannot be "
            "sampled while it is the pass's color attachment");
    }
    const std::uint32_t sample_count = vulkan_target->sample_count();
    if (desc.sample_count != sample_count) {
        throw std::invalid_argument(
            "begin_render_pass: descriptor sample count " + std::to_string(desc.sample_count) +
            " does not match target sample count " + std::to_string(sample_count));
    }
    // Rule 5 (ADR-099 4.3): depth is transient - LoadOp::Load has nothing to load, so a depth
    // pass rejects it the way the null backend does. The target's own has_depth decides, not the
    // descriptor's: a caller cannot ask this list to load depth it never created.
    const bool target_has_depth = vulkan_target->has_depth();
    if (target_has_depth && desc.load_op == rhi::LoadOp::Load) {
        throw std::invalid_argument("begin_render_pass: LoadOp::Load is not valid for a depth "
                                    "attachment");
    }

    // A command list records one command buffer; the first pass (or a copy that got there first)
    // begins it, and a later pass reopens rendering in the same submission. That is the render-pass
    // break/resume of the isolated-layer seam (docs/design/gpu/offscreen-layers.md, issue #242).
    if (!recording_) {
        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check_vk(vkBeginCommandBuffer(buffer_, &begin_info), "vkBeginCommandBuffer");
        recording_ = true;
        record_timestamp_begin();
    }
    current_target_ = vulkan_target;

    // end_render_pass leaves offscreen targets in TRANSFER_SRC for readback and swapchain
    // images in PRESENT_SRC. A Load frame preserves that layout instead of discarding it. A 4x
    // target renders into the multisample image (discarded after the resolve) and resolves into its
    // 1-sample image, which then becomes the readback source.
    const bool preserve = desc.load_op == rhi::LoadOp::Load;
    const bool present = vulkan_target->presentable();
    const bool multisampled = sample_count > 1;
    // loadOp=LOAD reads the existing color attachment, so the destination access must include
    // COLOR_ATTACHMENT_READ (otherwise validation reports a READ_AFTER_WRITE hazard).
    //
    // A preserving pass can only assume the layout the target has after a render: PRESENT_SRC for
    // swapchain images, TRANSFER_SRC for offscreen readback targets, COLOR_ATTACHMENT_OPTIMAL for
    // multisampled images. A fresh target image is UNDEFINED (including after a swapchain or
    // target recreation), so the old layout follows the target's history.
    const bool had_content = vulkan_target->content_initialized();
    // RHI 1.3: an offscreen target is in TRANSFER_SRC_OPTIMAL after a render pass, a region copy or
    // a blit, and in SHADER_READ_ONLY_OPTIMAL after a bind_sampled_target(). A preserving pass
    // therefore follows the target's tracked layout instead of assuming the transfer state; a
    // target that has never been rendered is UNDEFINED and is cleared instead.
    const VkImageLayout readable_layout = vulkan_target->image_layout() == VK_IMAGE_LAYOUT_UNDEFINED
                                              ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                              : vulkan_target->image_layout();
    const VkImageLayout previous_layout =
        !preserve || !had_content
            ? VK_IMAGE_LAYOUT_UNDEFINED
            : (multisampled ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                            : (present ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR : readable_layout));
    const bool preserving_existing = preserve && had_content;
    // A cleared pass on a target this list already used (a pooled target recycled in a frame,
    // offscreen-layers.md section 5e) must wait for the reads recorded before it, not TOP_OF_PIPE.
    const bool recycling = !preserve && had_content && !present && !multisampled;
    const VkAccessFlags color_access =
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | (preserve ? VK_ACCESS_COLOR_ATTACHMENT_READ_BIT : 0);
    // What the previous content becomes available from: a transfer read after a copy/blit, a shader
    // read after a sampled bind, nothing if fresh. Assignments keep -Wextra (an error) quiet.
    LayoutSource source{static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT), 0};
    if (multisampled) {
        if (preserving_existing) {
            source.stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            source.access = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        }
    } else if (present) {
        if (preserving_existing) {
            source.stage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
        }
    } else if (preserving_existing || recycling) {
        source = source_for_layout(readable_layout);
    }
    // The submission that renders an acquired swapchain image waits on its acquire semaphore at
    // COLOR_ATTACHMENT_OUTPUT (vulkan_command_list.cpp submit_async), so anything that executes
    // earlier in that submission - including this layout transition - is not ordered after the
    // acquisition. Synchronization validation reports that as WRITE_AFTER_READ; a barrier scoped to
    // the stage the wait covers is the execution dependency that fixes it.
    const bool waits_for_acquire = present && vulkan_target->frame_sync_pending();
    // The cast keeps both arms the same VkPipelineStageFlags type; mixing the enumerator with the
    // flags mask is -Wextra on GCC and warnings are errors.
    const VkPipelineStageFlags acquire_stage =
        static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    record_image_transition(buffer_, vulkan_target->image(), previous_layout,
                            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, source.access, color_access,
                            waits_for_acquire ? acquire_stage : source.stage,
                            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    if (multisampled) {
        record_image_transition(
            buffer_, vulkan_target->resolve_image(), VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    }
    // The owned depth image (RHI 1.28, slice 3): into attachment-optimal for the pass. It never
    // resolves (only color does) and it is discarded at the end, so there is no readable state to
    // track - each pass re-enters from UNDEFINED with a clear (or dont-care) load. The barrier
    // waits at ALL_COMMANDS with the depth access on the src side so the sync validator sees a
    // previous pass's depth write ordered before this pass's transition (a TOP_OF_PIPE src would
    // report WRITE_AFTER_WRITE on the second pass into one target), and syncs to
    // EARLY_FRAGMENT_TESTS, where the load clear executes.
    VkRenderingAttachmentInfo depth_attachment{};
    if (target_has_depth) {
        const VkAccessFlags depth_stage_access =
            static_cast<VkAccessFlags>(VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                       VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
        VkImageMemoryBarrier depth_barrier{};
        depth_barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        depth_barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        depth_barrier.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depth_barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        depth_barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        depth_barrier.image = vulkan_target->depth_image();
        depth_barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        depth_barrier.subresourceRange.levelCount = 1;
        depth_barrier.subresourceRange.layerCount = 1;
        depth_barrier.srcAccessMask = depth_stage_access;
        depth_barrier.dstAccessMask = depth_stage_access;
        vkCmdPipelineBarrier(buffer_, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                             VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT, 0, 0, nullptr, 0, nullptr,
                             1, &depth_barrier);
        depth_attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        depth_attachment.imageView = vulkan_target->depth_view();
        depth_attachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depth_attachment.loadOp = desc.load_op == rhi::LoadOp::Clear
                                      ? VK_ATTACHMENT_LOAD_OP_CLEAR
                                      : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        // Depth is never read back in V1, so it is discarded like the multisample color image.
        depth_attachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depth_attachment.clearValue.depthStencil.depth = desc.depth_clear;
        depth_attachment.clearValue.depthStencil.stencil = 0;
    }
    // 1x: the image being rendered is the readable one. 4x: the multisample image is discarded
    // after the resolve, so the tracked layout is the resolve image's.
    vulkan_target->mark_image_layout(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    VkRenderingAttachmentInfo attachment{};
    attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    attachment.imageView = vulkan_target->view();
    attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    // A Load pass on an image with no rendered content (fresh target, recreated swapchain image)
    // would read undefined pixels; clear it instead so the result is defined.
    attachment.loadOp =
        (preserve && !had_content) ? VK_ATTACHMENT_LOAD_OP_CLEAR : to_vk_load_op(desc.load_op);
    // For MSAA the multisample image is discarded after the resolve; only the resolved image is
    // stored. 1x targets keep the caller's store op.
    attachment.storeOp =
        multisampled ? VK_ATTACHMENT_STORE_OP_DONT_CARE : to_vk_store_op(desc.store_op);
    if (multisampled) {
        attachment.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        attachment.resolveImageView = vulkan_target->resolve_view();
        attachment.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    attachment.clearValue.color.float32[0] = desc.clear_color.r;
    attachment.clearValue.color.float32[1] = desc.clear_color.g;
    attachment.clearValue.color.float32[2] = desc.clear_color.b;
    attachment.clearValue.color.float32[3] = desc.clear_color.a;

    VkRenderingInfo rendering_info{};
    rendering_info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering_info.renderArea.offset = {0, 0};
    rendering_info.renderArea.extent = {desc.extent.width, desc.extent.height};
    rendering_info.layerCount = 1;
    rendering_info.colorAttachmentCount = 1;
    rendering_info.pColorAttachments = &attachment;
    rendering_info.pDepthAttachment = target_has_depth ? &depth_attachment : nullptr;

    vkCmdBeginRendering(buffer_, &rendering_info);
    render_pass_active_ = true;
}

void VulkanCommandList::end_render_pass() {
    if (!render_pass_active_ || current_target_ == nullptr) {
        return;
    }
    if (!usable()) {
        // The device was lost mid-recording; the command buffer is abandoned with the device.
        render_pass_active_ = false;
        return;
    }

    vkCmdEndRendering(buffer_);
    const bool present = current_target_->presentable();
    if (current_target_->sample_count() > 1) {
        // The resolve wrote the 1-sample image during the pass; the multisample image is discarded
        // (DONT_CARE). The resolved image becomes the readback source.
        record_image_transition(
            buffer_, current_target_->resolve_image(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT);
        current_target_->mark_image_layout(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    } else {
        record_image_transition(
            buffer_, current_target_->image(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            present ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, present ? 0 : VK_ACCESS_TRANSFER_READ_BIT,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            present ? VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT);
        current_target_->mark_image_layout(present ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
                                                   : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    }
    render_pass_active_ = false;
    // The pass that drew with a sampled bind is over, so the binding is consumed and the target may
    // be rendered into again (a recycled pooled target); bind-then-pass on it still throws.
    sampled_target_ = nullptr;
    // The target now holds a known layout (PRESENT_SRC / TRANSFER_SRC / COLOR_ATTACHMENT_OPTIMAL),
    // so a later preserving pass may transition from that layout instead of UNDEFINED.
    current_target_->mark_content_initialized();
}

void VulkanCommandList::bind_pipeline(const rhi::Pipeline& pipeline) {
    require_usable("bind_pipeline");
    const auto& vulkan_pipeline = vulkan_cast<const VulkanPipeline>(pipeline);
    if (vulkan_pipeline.epoch() != epoch_) {
        throw std::runtime_error("bind_pipeline: pipeline belongs to a lost device generation");
    }
    if (current_target_ != nullptr && render_pass_active_ &&
        vulkan_pipeline.sample_count() != current_target_->sample_count()) {
        throw std::runtime_error("bind_pipeline: pipeline sample count " +
                                 std::to_string(vulkan_pipeline.sample_count()) +
                                 " does not match target sample count " +
                                 std::to_string(current_target_->sample_count()));
    }
    current_pipeline_sample_count_ = vulkan_pipeline.sample_count();
    vkCmdBindPipeline(buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, vulkan_pipeline.handle());
    current_layout_ = vulkan_pipeline.layout();
    current_pipeline_ = &vulkan_pipeline;
}

void VulkanCommandList::bind_vertex_buffer(const rhi::Buffer& buffer) {
    require_usable("bind_vertex_buffer");
    const VkBuffer handle = vulkan_cast<const VulkanBuffer>(buffer).handle();
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(buffer_, 0, 1, &handle, &offset);
    vertex_buffer_bound_ = true;
}

void VulkanCommandList::bind_texture(std::uint32_t slot, const rhi::Texture& texture) {
    require_usable("bind_texture");
    if (current_layout_ == VK_NULL_HANDLE) {
        throw std::runtime_error("bind_texture: missing pipeline");
    }
    const VkDescriptorSet descriptor_set =
        vulkan_cast<const VulkanTexture>(texture).descriptor_set();
    vkCmdBindDescriptorSets(buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, current_layout_, slot, 1,
                            &descriptor_set, 0, nullptr);
    // A texture occupies the slot the sampled target had: sampling that target is no longer
    // recorded at it, so a pass on the target is legal again.
    sampled_target_ = nullptr;
}

void VulkanCommandList::set_viewport(const rhi::Viewport& viewport) {
    if (!usable()) {
        return;
    }
    VkViewport vk_viewport{};
    vk_viewport.x = viewport.x;
    vk_viewport.y = viewport.y;
    vk_viewport.width = viewport.width;
    vk_viewport.height = viewport.height;
    vk_viewport.minDepth = viewport.min_depth;
    vk_viewport.maxDepth = viewport.max_depth;
    vkCmdSetViewport(buffer_, 0, 1, &vk_viewport);
}

void VulkanCommandList::set_scissor(const rhi::Scissor& scissor) {
    if (!usable()) {
        return;
    }
    VkRect2D vk_scissor{};
    vk_scissor.offset = {scissor.x, scissor.y};
    vk_scissor.extent = {scissor.width, scissor.height};
    vkCmdSetScissor(buffer_, 0, 1, &vk_scissor);
}

void VulkanCommandList::push_constants(const void* data, std::size_t size) {
    if (!usable()) {
        return;
    }
    if (current_layout_ == VK_NULL_HANDLE) {
        throw std::runtime_error("push_constants: missing pipeline");
    }
    vkCmdPushConstants(buffer_, current_layout_,
                       VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                       static_cast<std::uint32_t>(size), data);
}

void VulkanCommandList::draw(std::uint32_t vertex_count, std::uint32_t first_vertex) {
    if (!usable()) {
        return;
    }
    // A depth pipeline drawn non-indexed into a depthless pass is the same rule-2 violation an
    // indexed draw is (ADR-099 4.3), rejected here so both draw paths fail the same way. The
    // LineList even-count half of rule 4 belongs to indexed draws only (the null backend's draw()
    // records without it); the indexed path enforces it in vulkan_draw3d.cpp.
    if (current_pipeline_ != nullptr) {
        const bool pass_has_depth = current_target_ != nullptr && current_target_->has_depth();
        if (!rhi::depth_state_fits_pass(current_pipeline_->depth_state(), pass_has_depth)) {
            throw std::invalid_argument(
                "draw: the bound pipeline tests or writes depth but the pass target has none");
        }
    }
    vkCmdDraw(buffer_, vertex_count, 1, first_vertex, 0);
}

void VulkanCommandList::blit_target(const rhi::RenderTarget& source,
                                    const rhi::RenderTarget& destination, rhi::Filter filter) {
    if (!usable()) {
        return;
    }
    const auto* vulkan_source = &vulkan_cast<const VulkanRenderTarget>(source);
    const auto* vulkan_destination = &vulkan_cast<const VulkanRenderTarget>(destination);
    if (vulkan_source->sample_count() != 1 || vulkan_destination->sample_count() != 1) {
        throw std::runtime_error("blit_target: multisampled targets are not supported");
    }
    if (vulkan_source->presentable()) {
        throw std::runtime_error("blit_target: swapchain images are not a blit source");
    }
    if (!vulkan_source->content_initialized()) {
        // The source has never been rendered, so there is nothing to resample and its image is
        // still in UNDEFINED layout.
        throw std::runtime_error("blit_target: the source target has no rendered content");
    }

    if (!recording_) {
        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check_vk(vkBeginCommandBuffer(buffer_, &begin_info), "vkBeginCommandBuffer(blit)");
        recording_ = true;
        record_timestamp_begin();
    }
    if (render_pass_active_) {
        throw std::runtime_error("blit_target: render pass is still active");
    }

    // The source is in TRANSFER_SRC after a render pass, a copy or a blit, and in SHADER_READ_ONLY
    // after a bind_sampled_target. Make it readable by the transfer stage from whichever state it
    // is in (RHI 1.3) instead of assuming the transfer state.
    if (vulkan_source->image_layout() != VK_IMAGE_LAYOUT_UNDEFINED &&
        vulkan_source->image_layout() != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
        const LayoutSource from = source_for_layout(vulkan_source->image_layout());
        record_image_transition(buffer_, vulkan_source->readback_image(),
                                vulkan_source->image_layout(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                from.access, VK_ACCESS_TRANSFER_READ_BIT, from.stage,
                                VK_PIPELINE_STAGE_TRANSFER_BIT);
        vulkan_source->mark_image_layout(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    }

    // The offscreen source is now in TRANSFER_SRC_OPTIMAL with its content made available to a
    // transfer read, so only the destination needs a barrier. The destination was presented before
    // (PRESENT_SRC) or is a fresh swapchain image (UNDEFINED).
    const bool destination_presentable = vulkan_destination->presentable();
    const bool destination_has_content = vulkan_destination->content_initialized();
    const bool waits_for_acquire =
        destination_presentable && vulkan_destination->frame_sync_pending();
    // A previously written destination is in the layout the last write left it in: PRESENT_SRC for
    // a swapchain image, TRANSFER_SRC or SHADER_READ_ONLY for an offscreen target.
    const VkImageLayout destination_previous =
        !destination_has_content
            ? VK_IMAGE_LAYOUT_UNDEFINED
            : (destination_presentable
                   ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
                   : (vulkan_destination->image_layout() == VK_IMAGE_LAYOUT_UNDEFINED
                          ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                          : vulkan_destination->image_layout()));
    // The submission waits on the acquire semaphore at TRANSFER (see submit_async), so the layout
    // transition that first writes the acquired image must be scoped to that stage as well.
    const VkPipelineStageFlags acquire_stage =
        static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_TRANSFER_BIT);
    record_image_transition(
        buffer_, vulkan_destination->image(), destination_previous,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
        waits_for_acquire ? acquire_stage
                          : static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT),
        VK_PIPELINE_STAGE_TRANSFER_BIT);

    VkImageBlit region{};
    region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.srcSubresource.mipLevel = 0;
    region.srcSubresource.baseArrayLayer = 0;
    region.srcSubresource.layerCount = 1;
    region.srcOffsets[0] = {0, 0, 0};
    region.srcOffsets[1] = {static_cast<std::int32_t>(vulkan_source->extent().width),
                            static_cast<std::int32_t>(vulkan_source->extent().height), 1};
    region.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.dstSubresource.mipLevel = 0;
    region.dstSubresource.baseArrayLayer = 0;
    region.dstSubresource.layerCount = 1;
    region.dstOffsets[0] = {0, 0, 0};
    region.dstOffsets[1] = {static_cast<std::int32_t>(vulkan_destination->extent().width),
                            static_cast<std::int32_t>(vulkan_destination->extent().height), 1};
    vkCmdBlitImage(buffer_, vulkan_source->readback_image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   vulkan_destination->image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region,
                   filter == rhi::Filter::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);

    record_image_transition(
        buffer_, vulkan_destination->image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        destination_presentable ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
                                : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        VK_ACCESS_TRANSFER_WRITE_BIT, destination_presentable ? 0 : VK_ACCESS_TRANSFER_READ_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        destination_presentable ? VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT
                                : VK_PIPELINE_STAGE_TRANSFER_BIT);

    // The submission is now a present of this destination: submit_async() derives the acquire wait
    // and the present semaphore from the target that was written, exactly as it does after a render
    // pass into a swapchain image.
    current_target_ = vulkan_destination;
    present_written_by_transfer_ = destination_presentable;
    vulkan_destination->mark_content_initialized();
    vulkan_destination->mark_image_layout(destination_presentable
                                              ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
                                              : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
}

bool VulkanCommandList::begin_gpu_timestamps(std::uint32_t slot) {
    // Must be armed before the first command: the begin timestamp has to precede the frame's work
    // to measure it, and a query reset cannot be recorded inside a render pass.
    if (!usable() || recording_ || submitted_) {
        return false;
    }
    if (owner_.timestamp_query_pool() == VK_NULL_HANDLE ||
        !owner_.timestamp_capability().usable()) {
        return false;
    }
    timestamp_pair_ = slot % VulkanDevice::kGpuTimestampSlots;
    timestamp_begin_pending_ = true;
    return true;
}

void VulkanCommandList::record_timestamp_begin() {
    if (!timestamp_begin_pending_) {
        return;
    }
    timestamp_begin_pending_ = false;
    const VkQueryPool pool = owner_.timestamp_query_pool();
    if (timestamp_pair_ == kNoTimestampPair || pool == VK_NULL_HANDLE) {
        return;
    }
    vkCmdResetQueryPool(buffer_, pool, timestamp_pair_ * 2, 2);
    vkCmdWriteTimestamp(buffer_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, pool, timestamp_pair_ * 2);
}

bool VulkanCommandList::gpu_frame_time_ms(double& out_ms) const {
    // The caller has already observed is_complete(); without WAIT_BIT this is a plain host query
    // of a query pair the GPU finished writing (a zero timeout, never a wait).
    if (!timestamp_recorded_ || !usable()) {
        return false;
    }
    return owner_.read_timestamp_pair(timestamp_pair_, out_ms);
}

} // namespace tessera::rendering::vulkan
