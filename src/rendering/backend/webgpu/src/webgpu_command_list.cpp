// SPDX-License-Identifier: MIT

// Built only by the wasm-webgpu preset (Emscripten); see webgpu_internal.hpp.

#include "webgpu_error_scope.hpp"
#include "webgpu_internal.hpp"

#include <array>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace tessera::rendering::webgpu {
namespace {

// Largest push-constant block the RHI uses is 112 bytes (Batched2DPushConstants); one slice each.
constexpr std::uint32_t kMaxPushConstantBytes = 256;
constexpr std::uint32_t kArenaSlices = 256; // 64 KiB per command list
// Distinct (pipeline layout, texture) pairs kept per command list; a frame binds a handful.
constexpr std::size_t kBindGroupCacheSize = 16;
// The stand-in for a storage buffer nobody bound; a binding may not be smaller than one vec4.
constexpr std::uint64_t kEmptyStorageBytes = 16;

struct Completion {
    bool done = false;
};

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

void on_work_done(WGPUQueueWorkDoneStatus, WGPUStringView, void* userdata, void*) {
    auto* state = static_cast<std::shared_ptr<Completion>*>(userdata);
    (*state)->done = true;
    delete state;
}

class WebGpuCommandList final : public WebGpuComputeCommands {
public:
    explicit WebGpuCommandList(std::shared_ptr<WebGpuContext> context)
        : WebGpuComputeCommands(context),
          context_(std::move(context)),
          completion_(std::make_shared<Completion>()) {
        WGPUCommandEncoderDescriptor desc = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
        encoder_ = wgpuDeviceCreateCommandEncoder(context_->device, &desc);
    }

    ~WebGpuCommandList() override {
        end_compute_pass();
        release_pass();
        release_groups();
        if (encoder_ != nullptr) {
            wgpuCommandEncoderRelease(encoder_);
        }
        if (empty_storage_ != nullptr) {
            wgpuBufferDestroy(empty_storage_);
            wgpuBufferRelease(empty_storage_);
        }
        if (arena_ != nullptr) {
            wgpuBufferDestroy(arena_);
            wgpuBufferRelease(arena_);
        }
    }

    void begin_render_pass(const rhi::RenderTarget& target,
                           const rhi::RenderTargetDesc& desc) override {
        if (pass_ != nullptr) {
            throw std::logic_error("WebGpuCommandList: render pass already open");
        }
        end_compute_pass();
        const auto& wgpu_target = static_cast<const WebGpuTargetViews&>(target);
        target_extent_ = target.extent();
        WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        color.view = wgpu_target.color_view();
        color.resolveTarget = wgpu_target.resolve_view();
        color.loadOp = to_wgpu(load_op(desc.load_op));
        color.storeOp = to_wgpu(store_op(desc.store_op));
        color.clearValue = {desc.clear_color.r, desc.clear_color.g, desc.clear_color.b,
                            desc.clear_color.a};
        WGPURenderPassDescriptor pass_desc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        pass_desc.colorAttachmentCount = 1;
        pass_desc.colorAttachments = &color;
        pass_ = wgpuCommandEncoderBeginRenderPass(encoder_, &pass_desc);
        // A pipeline bound before the pass (the sampled-target order: bind_pipeline ->
        // bind_sampled_target -> begin_render_pass) is applied now; a pipeline bound inside the
        // pass was applied by bind_pipeline().
        if (pipeline_ != nullptr) {
            wgpuRenderPassEncoderSetPipeline(pass_, pipeline_->handle());
        }
    }

    void end_render_pass() override {
        if (pass_ == nullptr) {
            throw std::logic_error("WebGpuCommandList: no open render pass");
        }
        wgpuRenderPassEncoderEnd(pass_);
        release_pass();
    }

    void bind_pipeline(const rhi::Pipeline& pipeline) override {
        pipeline_ = &static_cast<const WebGpuPipeline&>(pipeline);
        // A pipeline may be bound before the pass it draws into (RHI 1.3 sampled-target order),
        // so it is applied when the pass opens; inside a pass it is applied immediately.
        if (pass_ != nullptr) {
            wgpuRenderPassEncoderSetPipeline(pass_, pipeline_->handle());
        }
        dirty_ = true;
    }

    // RHI 1.12 (ADR-068). WebGPU has one bind group, so the storage buffer is binding 3 of group 0
    // (kBindingClipRecords) rather than a second set; `slot` 1 names it, as on Vulkan and null.
    // The group is built at draw time with the buffer, and the shader reads the buffer's contents
    // at draw time, so rewriting it between draws needs no rebind.
    void bind_storage_buffer(std::uint32_t slot, const rhi::Buffer& buffer) override {
        if (pipeline_ == nullptr) {
            throw std::logic_error("WebGpuCommandList: bind_storage_buffer needs a pipeline");
        }
        if (!pipeline_->declares_storage_buffer()) {
            throw std::logic_error(
                "WebGpuCommandList: the bound pipeline declares no storage buffer");
        }
        if (slot != 1) {
            throw std::invalid_argument(
                "WebGpuCommandList: the storage buffer is slot 1, not slot " +
                std::to_string(slot));
        }
        if (buffer.size() == 0) {
            throw std::invalid_argument("WebGpuCommandList: an empty buffer cannot be read");
        }
        storage_ = static_cast<const WebGpuBuffer&>(buffer).handle();
        storage_size_ = buffer.size();
        dirty_ = true;
    }

    void bind_vertex_buffer(const rhi::Buffer& buffer) override {
        const auto& wgpu_buffer = static_cast<const WebGpuBuffer&>(buffer);
        wgpuRenderPassEncoderSetVertexBuffer(require_pass(), 0, wgpu_buffer.handle(), 0,
                                             WGPU_WHOLE_SIZE);
    }

    void bind_texture(std::uint32_t slot, const rhi::Texture& texture) override {
        if (slot != 0) {
            throw std::invalid_argument("WebGpuCommandList: only texture slot 0 exists");
        }
        texture_ = &static_cast<const WebGpuTexture&>(texture);
        sampled_target_ = nullptr;
        dirty_ = true;
    }

    // RHI 1.3: a render target bound as a texture. WebGPU has no image layouts - the target's
    // texture already carries TEXTURE_BINDING usage from its creation (render_target_usage) - so
    // the bind records no transition and the bind group is built at draw time, exactly like a
    // texture.
    void bind_sampled_target(std::uint32_t slot, const rhi::RenderTarget& target) override {
        if (pass_ != nullptr) {
            throw std::logic_error("WebGpuCommandList: render pass is still open");
        }
        if (slot != 0) {
            throw std::invalid_argument("WebGpuCommandList: only texture slot 0 exists");
        }
        // A canvas image is presentable and has no sampled view contract (see the RHI rule).
        if (target.presentable()) {
            throw std::invalid_argument(
                "WebGpuCommandList: a swapchain image cannot be bound as a sampled target");
        }
        sampled_target_ = &static_cast<const WebGpuTargetViews&>(target);
        texture_ = nullptr;
        dirty_ = true;
    }

    void set_viewport(const rhi::Viewport& viewport) override {
        wgpuRenderPassEncoderSetViewport(require_pass(), viewport.x, viewport.y, viewport.width,
                                         viewport.height, viewport.min_depth, viewport.max_depth);
    }

    void set_scissor(const rhi::Scissor& scissor) override {
        const rhi::Scissor clamped = clamp_scissor(scissor, target_extent_);
        wgpuRenderPassEncoderSetScissorRect(require_pass(), static_cast<std::uint32_t>(clamped.x),
                                            static_cast<std::uint32_t>(clamped.y), clamped.width,
                                            clamped.height);
    }

    void push_constants(const void* data, std::size_t size) override {
        if (size > kMaxPushConstantBytes) {
            throw std::out_of_range("WebGpuCommandList: push-constant block too large");
        }
        std::memcpy(push_.data(), data, size);
        push_size_ = static_cast<std::uint32_t>(size);
        dirty_ = true;
    }

    void draw(std::uint32_t vertex_count, std::uint32_t first_vertex) override {
        WGPURenderPassEncoder pass = require_pass();
        if (pipeline_ == nullptr || (texture_ == nullptr && sampled_target_ == nullptr)) {
            throw std::logic_error(
                "WebGpuCommandList: draw needs a pipeline and a texture or sampled target");
        }
        if (dirty_) {
            flush_bind_group(pass);
        }
        wgpuRenderPassEncoderDraw(pass, vertex_count, 1, first_vertex, 0);
    }

    void copy_target_to_buffer(const rhi::RenderTarget& target, rhi::Buffer& buffer) override {
        if (target.presentable()) {
            throw std::invalid_argument(
                "WebGpuCommandList: a swapchain image is not a readback source");
        }
        const auto& wgpu_target = static_cast<const WebGpuRenderTarget&>(target);
        auto& wgpu_buffer = static_cast<WebGpuBuffer&>(buffer);
        end_compute_pass();
        const rhi::Extent2D extent = target.extent();
        if (buffer.size() < readback_buffer_size(extent, target.format())) {
            throw std::out_of_range("WebGpuCommandList: readback buffer is too small");
        }
        WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        src.texture = wgpu_target.resolved_texture();
        WGPUTexelCopyBufferInfo dst = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
        dst.buffer = wgpu_buffer.handle();
        dst.layout.bytesPerRow = padded_bytes_per_row(extent.width, target.format());
        dst.layout.rowsPerImage = extent.height;
        const WGPUExtent3D size{extent.width, extent.height, 1};
        wgpuCommandEncoderCopyTextureToBuffer(encoder_, &src, &dst, &size);
    }

    // WebGPU exposes no filtered image blit on a command encoder; a resample is a textured draw.
    // The adaptive render scale reports `supports_blit() == false` on this backend (the default of
    // rhi::Device), so this path is never reached by a frame; it throws instead of silently
    // presenting an unscaled image if a caller ignores the capability query.
    void blit_target(const rhi::RenderTarget&, const rhi::RenderTarget&, rhi::Filter) override {
        throw std::logic_error(
            "WebGpuCommandList: blit_target is unavailable; check Device::supports_blit()");
    }

    // WebGPU's plain texture copy; the encoder has no filtered-blit equivalent. Both targets are
    // 1-sample offscreen targets with the same format (RHI contract), so this is one
    // wgpuCommandEncoderCopyTextureToTexture: WebGPU tracks texture transitions itself, there is no
    // layout to restore like Vulkan's TRANSFER_SRC state.
    void copy_target_region(const rhi::RenderTarget& source, const rhi::Scissor& source_region,
                            const rhi::RenderTarget& destination,
                            rhi::Offset2D destination_offset) override {
        if (pass_ != nullptr) {
            throw std::logic_error("WebGpuCommandList: render pass is still open");
        }
        // Checked before the casts below: a canvas target is not a `WebGpuRenderTarget`.
        if (source.presentable() || destination.presentable()) {
            throw std::invalid_argument(
                "WebGpuCommandList: swapchain images are not copy sources or destinations");
        }
        const auto& wgpu_source = static_cast<const WebGpuRenderTarget&>(source);
        const auto& wgpu_destination = static_cast<const WebGpuRenderTarget&>(destination);
        if (&wgpu_source == &wgpu_destination) {
            throw std::invalid_argument(
                "WebGpuCommandList: source and destination must be different targets");
        }
        if (source.sample_count() != 1 || destination.sample_count() != 1) {
            throw std::invalid_argument(
                "WebGpuCommandList: multisampled targets are not supported");
        }
        if (source.format() != destination.format()) {
            throw std::invalid_argument("WebGpuCommandList: source and destination formats differ");
        }
        if (!region_fits(source_region, source.extent())) {
            throw std::invalid_argument("WebGpuCommandList: source region exceeds the target");
        }
        if (!offset_region_fits(destination_offset, source_region, destination.extent())) {
            throw std::invalid_argument(
                "WebGpuCommandList: destination offset plus region exceeds the target");
        }

        end_compute_pass();
        WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        src.texture = wgpu_source.resolved_texture();
        src.origin = {static_cast<std::uint32_t>(source_region.x),
                      static_cast<std::uint32_t>(source_region.y), 0};
        WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        dst.texture = wgpu_destination.resolved_texture();
        dst.origin = {static_cast<std::uint32_t>(destination_offset.x),
                      static_cast<std::uint32_t>(destination_offset.y), 0};
        const WGPUExtent3D size{source_region.width, source_region.height, 1};
        wgpuCommandEncoderCopyTextureToTexture(encoder_, &src, &dst, &size);
    }

    // A browser cannot block on the GPU; use submit_async() and poll is_complete().
    void submit() override {
        throw std::logic_error(
            "WebGpuCommandList: synchronous submit is unavailable in the browser");
    }

    void submit_async() override {
        if (pass_ != nullptr) {
            throw std::logic_error("WebGpuCommandList: render pass still open");
        }
        end_compute_pass();
        // Encoder errors (a bad bind, a destroyed resource) are only reported at finish/submit.
        const ErrorScopeGuard errors(context_, "submit");
        WGPUCommandBufferDescriptor desc = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
        WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder_, &desc);
        wgpuQueueSubmit(context_->queue, 1, &commands);
        wgpuCommandBufferRelease(commands);

        WGPUQueueWorkDoneCallbackInfo info = WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
        info.mode = WGPUCallbackMode_AllowSpontaneous;
        info.callback = on_work_done;
        info.userdata1 = new std::shared_ptr<Completion>(completion_);
        wgpuQueueOnSubmittedWorkDone(context_->queue, info);
    }

    [[nodiscard]] bool is_complete() const override {
        return completion_->done;
    }

    // Single-threaded Wasm cannot spin for the callback, so a wait is a poll.
    [[nodiscard]] bool wait(std::uint64_t) override {
        return completion_->done;
    }

protected:
    [[nodiscard]] WGPUCommandEncoder compute_encoder() const override {
        return encoder_;
    }
    [[nodiscard]] bool render_pass_open() const override {
        return pass_ != nullptr;
    }

private:
    WGPURenderPassEncoder require_pass() const {
        if (pass_ == nullptr) {
            throw std::logic_error("WebGpuCommandList: no open render pass");
        }
        return pass_;
    }

    void release_pass() {
        if (pass_ != nullptr) {
            wgpuRenderPassEncoderRelease(pass_);
            pass_ = nullptr;
        }
        pipeline_ = nullptr;
        texture_ = nullptr;
        sampled_target_ = nullptr;
        dirty_ = false;
    }

    void flush_bind_group(WGPURenderPassEncoder pass) {
        const std::uint32_t stride = uniform_slice_stride(pipeline_->uniform_size());
        if (arena_ == nullptr) {
            WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
            desc.usage = buffer_usage_bits::kUniform | buffer_usage_bits::kCopyDst;
            desc.size = static_cast<std::uint64_t>(kUniformSliceAlignment) * kArenaSlices;
            arena_ = wgpuDeviceCreateBuffer(context_->device, &desc);
        }
        if (next_slice_ >= kArenaSlices) {
            throw std::length_error("WebGpuCommandList: uniform arena exhausted");
        }
        const std::uint32_t offset = next_slice_ * kUniformSliceAlignment;
        next_slice_ += stride / kUniformSliceAlignment;
        std::array<std::uint8_t, kMaxPushConstantBytes> padded{};
        std::memcpy(padded.data(), push_.data(), push_size_);
        wgpuQueueWriteBuffer(context_->queue, arena_, offset, padded.data(),
                             pipeline_->uniform_size());

        wgpuRenderPassEncoderSetBindGroup(pass, 0, bind_group(), 1, &offset);
        dirty_ = false;
    }

    // The arena and its binding size are fixed per pipeline, so a group depends only on the layout
    // and the texture; push-constant changes move the dynamic offset instead of making a new group.
    WGPUBindGroup bind_group() {
        const WGPUBindGroupLayout layout = pipeline_->bind_group_layout();
        std::uint64_t storage_size = 0;
        const WGPUTextureView view =
            sampled_target_ != nullptr ? sampled_target_->sampled_view() : texture_->view();
        const WGPUSampler sampler =
            sampled_target_ != nullptr ? sampled_target_->sampler() : texture_->sampler();
        for (const CachedGroup& cached : groups_) {
            if (cached.group != nullptr && cached.layout == layout && cached.view == view &&
                cached.sampler == sampler && cached.size == pipeline_->uniform_size() &&
                cached.storage == storage_for_group(storage_size)) {
                return cached.group;
            }
        }
        std::array<WGPUBindGroupEntry, 4> entries{};
        for (auto& entry : entries) {
            entry = WGPU_BIND_GROUP_ENTRY_INIT;
        }
        entries[0].binding = kBindingPushConstants;
        entries[0].buffer = arena_;
        entries[0].size = pipeline_->uniform_size();
        entries[1].binding = kBindingTexture;
        entries[1].textureView = view;
        entries[2].binding = kBindingSampler;
        entries[2].sampler = sampler;
        const WGPUBuffer storage = storage_for_group(storage_size);
        if (storage != nullptr) {
            entries[3].binding = kBindingClipRecords;
            entries[3].buffer = storage;
            entries[3].size = storage_size;
        }
        WGPUBindGroupDescriptor desc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        desc.layout = layout;
        desc.entryCount = storage != nullptr ? entries.size() : entries.size() - 1;
        desc.entries = entries.data();
        // Round-robin eviction; a pass that already bound the evicted group keeps its own ref.
        CachedGroup& slot = groups_[next_group_];
        next_group_ = (next_group_ + 1) % groups_.size();
        if (slot.group != nullptr) {
            wgpuBindGroupRelease(slot.group);
        }
        slot = {layout,  view,
                sampler, pipeline_->uniform_size(),
                storage, wgpuDeviceCreateBindGroup(context_->device, &desc)};
        return slot.group;
    }

    void release_groups() {
        for (CachedGroup& cached : groups_) {
            if (cached.group != nullptr) {
                wgpuBindGroupRelease(cached.group);
                cached.group = nullptr;
            }
        }
    }

    struct CachedGroup {
        WGPUBindGroupLayout layout = nullptr;
        WGPUTextureView view = nullptr;
        WGPUSampler sampler = nullptr;
        std::uint32_t size = 0;
        WGPUBuffer storage = nullptr;
        WGPUBindGroup group = nullptr;
    };

    // The storage buffer only belongs in a group whose layout declares it; a pipeline without one
    // must never get the entry, whatever an earlier bind left behind. A pipeline that declares one
    // but is drawn before any bind (the glass composite shares the layout and never reads it) gets
    // a small empty buffer, because a bind group must fill every entry its layout declares.
    // Like the Vulkan set, the bound buffer belongs to the command list, not to one render pass.
    [[nodiscard]] WGPUBuffer storage_for_group(std::uint64_t& size) {
        if (!pipeline_->declares_storage_buffer()) {
            size = 0;
            return nullptr;
        }
        if (storage_ != nullptr) {
            size = storage_size_;
            return storage_;
        }
        if (empty_storage_ == nullptr) {
            WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
            desc.usage = buffer_usage_bits::kStorage;
            desc.size = kEmptyStorageBytes;
            empty_storage_ = wgpuDeviceCreateBuffer(context_->device, &desc);
        }
        size = kEmptyStorageBytes;
        return empty_storage_;
    }

    std::shared_ptr<WebGpuContext> context_;
    std::shared_ptr<Completion> completion_;
    // Resources outlive the command list (RHI contract), so cached handles cannot dangle.
    std::array<CachedGroup, kBindGroupCacheSize> groups_{};
    std::size_t next_group_ = 0;
    WGPUCommandEncoder encoder_ = nullptr;
    WGPURenderPassEncoder pass_ = nullptr;
    WGPUBuffer arena_ = nullptr;
    std::uint32_t next_slice_ = 0;
    const WebGpuPipeline* pipeline_ = nullptr;
    const WebGpuTexture* texture_ = nullptr;
    // RHI 1.12: the bound clip-record buffer and its size; null until bind_storage_buffer.
    WGPUBuffer storage_ = nullptr;
    std::uint64_t storage_size_ = 0;
    WGPUBuffer empty_storage_ = nullptr;
    // RHI 1.3: the render target bound as a texture instead of `texture_`; the two are exclusive.
    const WebGpuTargetViews* sampled_target_ = nullptr;
    std::array<std::uint8_t, kMaxPushConstantBytes> push_{};
    std::uint32_t push_size_ = 0;
    rhi::Extent2D target_extent_;
    bool dirty_ = false;
};

} // namespace

std::unique_ptr<rhi::CommandList> make_command_list(std::shared_ptr<WebGpuContext> context) {
    return std::make_unique<WebGpuCommandList>(std::move(context));
}

} // namespace tessera::rendering::webgpu
