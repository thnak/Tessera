// SPDX-License-Identifier: MIT

#include "null_resources.hpp"
#include "null_targets.hpp"
#include "pipeline_cache_blob.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/null/null_swapchain.hpp"

#include <algorithm>
#include <cstring>
#include <expected>
#include <stdexcept>
#include <string>
#include <utility>

namespace tessera::rendering::null {
namespace {

static_assert(rhi::kRhiVersionMajor == 1, "Null backend implements RHI 1.x");

// The external-texture counters of a null device (RHI 1.35). A private interface so the accessor
// can hand them out without naming the concrete device, the way NullDeviceControl does.
class NullExternalTextureControl {
public:
    virtual ~NullExternalTextureControl() = default;
    [[nodiscard]] virtual NullExternalTextureStats& external_texture_stats() = 0;
};

class NullDevice final : public rhi::Device,
                         public NullDeviceControl,
                         public NullExternalTextureControl {
public:
    explicit NullDevice(bool compute = false, bool draw3d = false, bool external = false)
        : compute_(compute),
          draw3d_(draw3d),
          external_(external) {
        identity_.backend = rhi::Backend::Null;
        identity_.rhi_version = rhi::kRhiVersion;
    }

    [[nodiscard]] rhi::Backend backend() const override {
        return rhi::Backend::Null;
    }

    [[nodiscard]] rhi::RhiCapabilities capabilities() const override {
        return rhi::RhiCapabilities{rhi::Backend::Null, rhi::kRhiVersion, timestamp_capability()};
    }

    // ADR-144: the null backend records the pipeline cache blob so its identity, corrupt-blob drop,
    // mismatch drop and round trip are testable without a GPU.
    [[nodiscard]] rhi::DeviceIdentity device_identity() const override {
        return identity_;
    }
    bool load_pipeline_cache(std::span<const std::uint8_t> data) override {
        rhi_detail::PipelineCacheBlobView view;
        if (!rhi_detail::decode_pipeline_cache_blob(data, identity_, view)) {
            ++pipeline_cache_rejections_;
            return false;
        }
        pipeline_cache_payload_.assign(view.payload.begin(), view.payload.end());
        ++pipeline_cache_loads_;
        return true;
    }
    [[nodiscard]] std::vector<std::uint8_t> pipeline_cache_data() const override {
        if (pipeline_cache_payload_.empty()) {
            return {};
        }
        ++pipeline_cache_serializations_;
        return rhi_detail::encode_pipeline_cache_blob(identity_, pipeline_cache_payload_);
    }

    // Issue #1790: memory reporting is a test-supplied snapshot (zero by default, the existing
    // null-backend contract).
    [[nodiscard]] rhi::DeviceMemoryStats memory_statistics() const override {
        return stats_;
    }

    void set_memory_statistics(const rhi::DeviceMemoryStats& stats) override {
        stats_ = stats;
    }

    void set_texture_creation_failures(std::uint32_t count) override {
        texture_failures_ = count;
    }

    void set_device_identity(const rhi::DeviceIdentity& identity) override {
        identity_ = identity;
    }
    [[nodiscard]] std::size_t pipeline_cache_loads() const override {
        return pipeline_cache_loads_;
    }
    [[nodiscard]] std::size_t pipeline_cache_rejections() const override {
        return pipeline_cache_rejections_;
    }
    [[nodiscard]] std::size_t pipeline_cache_serializations() const override {
        return pipeline_cache_serializations_;
    }
    [[nodiscard]] std::size_t wait_idle_calls() const override {
        return wait_idle_calls_;
    }
    [[nodiscard]] NullExternalTextureStats& external_texture_stats() override {
        return external_texture_stats_;
    }

    // RHI 1.35 (issue #1302): the opt-in external-texture device reports every handle family and
    // format, including NV12 sampling (the record stands in for the pixels). The default null
    // device reports nothing, so a capability probe never routes a run down a path it cannot
    // execute.
    [[nodiscard]] rhi::ExternalTextureCaps external_texture_caps() const override {
        if (!external_) {
            return {};
        }
        rhi::ExternalTextureCaps caps;
        caps.d3d11_texture = true;
        caps.d3d12_resource = true;
        caps.bgra8 = true;
        caps.rgba8 = true;
        caps.nv12 = true;
        caps.nv12_sampling = true;
        caps.p010 = true;
        caps.nv12_split = true;
        caps.p010_split = true;
        caps.fence_sync = true;
        return caps;
    }
    std::expected<std::unique_ptr<rhi::ExternalTexture>, rhi::ExternalTextureError>
    import_external_texture(const rhi::ExternalTextureDesc& desc) override {
        // The shape rule every backend shares, then the sampled-only rule, then the capability;
        // the order is the contract's (device.hpp).
        if (!rhi::valid_external_texture_desc(desc)) {
            return std::unexpected(rhi::ExternalTextureError::InvalidArgument);
        }
        if (desc.usage != rhi::ExternalTextureUsage::Sampled) {
            ++external_texture_stats_.sampled_only_refusals;
            return std::unexpected(rhi::ExternalTextureError::SampledOnly);
        }
        if (!external_) {
            ++external_texture_stats_.unsupported_caps_rejections;
            return std::unexpected(rhi::ExternalTextureError::Unsupported);
        }
        ++external_texture_stats_.imports;
        return std::make_unique<NullExternalTexture>(desc, external_texture_stats_);
    }

    // Null parity: declares 4x support for every format it accepts so MSAA code paths are testable
    // without a GPU. It enforces the same 1/4 validation rules as the Vulkan backend.
    [[nodiscard]] bool supports_sample_count(rhi::TextureFormat,
                                             std::uint32_t sample_count) const override {
        return rhi::is_supported_sample_count(sample_count);
    }

    // Null parity for the dual-source capability (RHI 1.5, issue #471). The null backend consumes
    // no fragment output and rasterizes nothing, so every blend mode the RHI defines is equally
    // representable: it records the request (NullPipeline::blend_mode) instead of blending.
    // Reporting true is what lets the structural tests exercise the mode on any machine, and it is
    // paired with that record so "supported" is never an unobserved claim; a test asserts the
    // recorded mode.
    [[nodiscard]] bool supports_dual_source_blend() const override {
        return true;
    }
    // The null device records a mipmapped texture's level count (`Texture::levels()`) so a test can
    // assert what the caller asked for; there is no pixel chain to build.
    [[nodiscard]] bool supports_texture_mipmaps(rhi::TextureFormat) const override {
        return true;
    }

    // Null parity for the storage-buffer capability (RHI 1.12, ADR-068). The null backend reads no
    // shader data, so a read-only storage buffer is representable: it records the bind
    // (NullStorageBufferBind) instead of reading it. Reporting true is what lets the structural
    // tests exercise the path on any machine, and it is paired with that record so "supported" is
    // never an unobserved claim; a test asserts the recorded slot and size.
    [[nodiscard]] bool supports_storage_buffers() const override {
        return true;
    }

    // RHI 1.20 (ADR-076): the null device has no shader, so "supports" means it records the one
    // gradient quad a real backend would draw, which is what the draw-count tests observe. Paired
    // with the storage-buffer record above for the same reason: the claim is observable.
    [[nodiscard]] bool supports_analytic_gradients() const override {
        return true;
    }

    // Null parity for the second sampled image (RHI 1.27): the null backend records both sampled
    // binds (NullSampledTargetBind carries the slot), so reporting true is observable rather than
    // an unobserved claim, like the storage-buffer record above. The structural blend test reads
    // the two binds of its composite pass.
    [[nodiscard]] bool supports_second_sampled_target() const override {
        return true;
    }

    // Null parity for the buffer-to-texture copy (RHI 1.17, ADR-072). The null buffers and textures
    // keep real bytes, so the copy moves them (and validates exactly what Vulkan validates); it is
    // paired with a record (NullBufferTextureCopy) so "supported" is never an unobserved claim.
    // Compute stays unsupported, so a staging buffer is the source a null test can fill.
    [[nodiscard]] bool supports_buffer_texture_copy() const override {
        return true;
    }

    std::unique_ptr<rhi::Buffer> create_buffer(const rhi::BufferDesc& desc) override {
        // Validating-backend parity: Vulkan cannot create a zero-size buffer, so the null backend
        // refuses the same request with the same error (RHI 1.12).
        if (desc.size == 0) {
            throw std::invalid_argument("null create_buffer: a buffer needs a non-zero size");
        }
        return std::make_unique<NullBuffer>(desc.size, desc.usage);
    }

    std::unique_ptr<rhi::Texture> create_texture(const rhi::TextureDesc& desc) override {
        if (!rhi::valid_texture_levels(desc)) {
            throw std::invalid_argument("null create_texture: invalid mip level count");
        }
        if (!rhi::is_supported_sample_count(desc.sample_count)) {
            throw std::invalid_argument("null create_texture: unsupported sample count");
        }
        if (texture_failures_ > 0) {
            --texture_failures_;
            throw std::runtime_error("null create_texture: out of device memory (injected)");
        }
        return std::make_unique<NullTexture>(desc);
    }

    std::unique_ptr<rhi::Pipeline> create_pipeline(const rhi::PipelineDesc& desc) override {
        if (!rhi::is_supported_sample_count(desc.sample_count)) {
            throw std::invalid_argument("null create_pipeline: unsupported sample count");
        }
        // Depth state is a capability ask (RHI 1.28, rule 1): a device without depth attachment
        // refuses instead of building a pipeline whose depth state can never be honoured. The
        // whole descriptor is kept (NullPipeline) so a structural test reads the recorded state.
        if (!draw3d_ && (desc.depth.test || desc.depth.write)) {
            throw std::runtime_error("null create_pipeline: this backend has no depth attachment "
                                     "(draw3d_capabilities().depth_attachment is false)");
        }
        if (pipeline_cache_payload_.empty()) {
            pipeline_cache_payload_ = {'n', 'u', 'l', 'l'};
        }
        return std::make_unique<NullPipeline>(desc);
    }

    std::unique_ptr<rhi::RenderTarget>
    create_render_target(const rhi::RenderTargetDesc& desc) override {
        // Rule 1 capability refusals, in the order a real backend checks them; the range check
        // itself (rule 5) is in NullRenderTarget, before device support, like valid_texture_levels.
        if (desc.depth_attachment && !draw3d_) {
            throw std::runtime_error(
                "null create_render_target: this backend has no depth attachment "
                "(draw3d_capabilities().depth_attachment is false)");
        }
        return std::make_unique<NullRenderTarget>(desc);
    }

    std::unique_ptr<rhi::CommandList> create_command_list() override {
        return std::make_unique<NullCommandList>(compute_, draw3d_, external_);
    }

    // Draw 3D is opt-in (create_null_3d_device): the default null device keeps answering all-false
    // so every existing null-device test is unchanged, and a 3D request is a capability refusal
    // (std::runtime_error), never a silent success. A 3D device answers the fixed all-true set.
    [[nodiscard]] rhi::Draw3dCapabilities draw3d_capabilities() const override {
        if (!draw3d_) {
            return {};
        }
        return rhi::Draw3dCapabilities{true, true, true, true};
    }

    // Compute is opt-in (create_null_compute_device): the default null device keeps answering false
    // so nothing that probes the capability starts taking a GPU route it cannot execute.
    [[nodiscard]] bool supports_compute() const override {
        return compute_;
    }
    // A fixed set (the usual desktop floor), so a test reading it is deterministic. The subgroup
    // size is 0 (unreported): the null backend has no subgroup.
    [[nodiscard]] rhi::ComputeCapabilities compute_capabilities() const override {
        if (!compute_) {
            return {};
        }
        rhi::ComputeCapabilities caps;
        caps.max_workgroup_size_x = 1024;
        caps.max_workgroup_size_y = 1024;
        caps.max_workgroup_size_z = 64;
        caps.max_workgroup_invocations = 1024;
        caps.max_workgroup_count = 65535;
        caps.max_shared_memory_bytes = 32768;
        caps.indirect_dispatch = true;
        caps.buffer_atomics = true;
        return caps;
    }
    std::unique_ptr<rhi::ComputePipeline>
    create_compute_pipeline(const rhi::ComputePipelineDesc& desc) override {
        if (!compute_) {
            throw std::runtime_error("create_compute_pipeline: this backend has no compute "
                                     "(supports_compute() is false)");
        }
        if (desc.spirv == nullptr || desc.spirv_size == 0 || desc.spirv_size % 4 != 0) {
            throw std::invalid_argument(
                "null create_compute_pipeline: SPIR-V is empty or not word-sized");
        }
        if (desc.storage_buffer_count == 0 ||
            desc.storage_buffer_count > rhi::kMaxComputeStorageBuffers ||
            desc.push_constant_size % 4 != 0) {
            throw std::invalid_argument(
                "null create_compute_pipeline: storage_buffer_count must be "
                "1..kMaxComputeStorageBuffers and push_constant_size a "
                "multiple of 4");
        }
        return std::make_unique<NullComputePipeline>(desc.storage_buffer_count,
                                                     desc.push_constant_size);
    }

    std::expected<std::unique_ptr<rhi::Swapchain>, rhi::SwapchainError>
    create_swapchain(const rhi::SwapchainDesc& desc) override {
        if (desc.image_count < 2) {
            return std::unexpected(rhi::SwapchainError::NotSupported);
        }
        std::unique_ptr<rhi::Swapchain> swapchain = std::make_unique<NullSwapchain>(desc);
        return swapchain;
    }

    void wait_idle() override {
        ++wait_idle_calls_;
    }

private:
    bool compute_ = false;
    bool draw3d_ = false;
    bool external_ = false;
    NullExternalTextureStats external_texture_stats_;
    rhi::DeviceMemoryStats stats_;
    std::uint32_t texture_failures_ = 0;
    rhi::DeviceIdentity identity_;
    std::vector<std::uint8_t> pipeline_cache_payload_;
    std::size_t pipeline_cache_loads_ = 0;
    std::size_t pipeline_cache_rejections_ = 0;
    // `pipeline_cache_data()` is const and still records what it handed out, so a test can assert
    // the serialization count without a second accessor on the device itself.
    mutable std::size_t pipeline_cache_serializations_ = 0;
    // Device-wide waits requested through the RHI (ADR-145 teardown proof).
    std::size_t wait_idle_calls_ = 0;
};

} // namespace

NullDeviceControl* null_device_control(rhi::Device& device) noexcept {
    return dynamic_cast<NullDeviceControl*>(&device);
}

NullExternalTextureStats* null_external_texture_stats(rhi::Device& device) noexcept {
    if (auto* control = dynamic_cast<NullExternalTextureControl*>(&device)) {
        return &control->external_texture_stats();
    }
    return nullptr;
}

std::unique_ptr<rhi::Device> create_null_device(const rhi::DeviceDesc&) {
    return std::make_unique<NullDevice>();
}

std::unique_ptr<rhi::Device> create_null_compute_device(const rhi::DeviceDesc&) {
    return std::make_unique<NullDevice>(true);
}

std::unique_ptr<rhi::Device> create_null_3d_device(const rhi::DeviceDesc&) {
    return std::make_unique<NullDevice>(false, true);
}

std::unique_ptr<rhi::Device> create_null_external_texture_device(const rhi::DeviceDesc&) {
    return std::make_unique<NullDevice>(false, false, true);
}

} // namespace tessera::rendering::null
