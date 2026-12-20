// SPDX-License-Identifier: MIT

#include "conformance_backend.hpp"
#include "tessera/rendering/gpu/shader_ids.hpp"
#include "tessera/rendering/gpu/vertex2d.hpp"
#include "tessera/rendering/null/null_device.hpp"
#if defined(TESSERA_TEST_HAS_VULKAN)
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/storage_probe_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#endif
#if defined(TESSERA_TEST_HAS_D3D12)
#include "tessera/rendering/d3d12/d3d12_device.hpp"
#endif
#if defined(TESSERA_TEST_HAS_D3D11)
#include "tessera/rendering/d3d11/d3d11_device.hpp"
#endif
#if defined(TESSERA_TEST_HAS_METAL)
#include "tessera/rendering/metal/metal_device.hpp"
#include "tessera/rendering/metal/metal_shader_registry.hpp"
#endif

#include <exception>
#include <utility>

namespace tessera::tests::gpu::conformance {
namespace {

using namespace tessera::rendering;

BackendProfile profile_for(const rhi::Device& device) {
    BackendProfile profile;
    profile.device = true;
    profile.buffer_readback = true;
    profile.buffer_bounds = true;
    profile.render_target = true;
    profile.texture = true;
    profile.pipeline = true;
    profile.command_list = true;
    profile.device_status = true;
    profile.gpu_timestamps = device.timestamp_capability().usable();
    profile.storage_buffer = device.supports_storage_buffers();
    return profile;
}

OpenedBackend open_null() {
    OpenedBackend opened;
    opened.name = "null";
    opened.device = null::create_null_device(rhi::DeviceDesc{});
    if (opened.device == nullptr || opened.device->backend() != rhi::Backend::Null) {
        opened.device.reset();
        opened.unavailable_reason = "the null backend did not return a null device";
        return opened;
    }
    opened.profile = profile_for(*opened.device);
    return opened;
}

OpenedBackend open_vulkan() {
    OpenedBackend opened;
    opened.name = "vulkan";
#if defined(TESSERA_TEST_HAS_VULKAN)
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::Vulkan;
    desc.validation = false;
    try {
        opened.device = vulkan::create_vulkan_device(desc);
    } catch (const std::exception&) {
        opened.device.reset();
        opened.unavailable_reason = "no Vulkan device could be created";
        return opened;
    }
    if (opened.device == nullptr || opened.device->backend() != rhi::Backend::Vulkan) {
        opened.device.reset();
        opened.unavailable_reason = "the Vulkan backend did not return a Vulkan device";
        return opened;
    }
    opened.profile = profile_for(*opened.device);
#else
    opened.unavailable_reason = "the Vulkan backend is not part of this build";
#endif
    return opened;
}

OpenedBackend open_webgpu() {
    OpenedBackend opened;
    opened.name = "webgpu";
    // The WebGPU device wraps a host-provided WGPUDevice/WGPUQueue (browser canvas or a native
    // Dawn/wgpu instance). This headless conformance runner owns no such host, so the arm is
    // selectable but reports a fixed reason instead of pretending to have a device. When a host
    // integration lands (webgpu.yml), it passes the handles through and this branch grows a real
    // creation path.
#if defined(TESSERA_TEST_HAS_WEBGPU)
    opened.unavailable_reason =
        "the WebGPU backend needs a host-provided WGPUDevice; this runner has no browser or native "
        "host";
#else
    opened.unavailable_reason = "the WebGPU backend is not part of this build";
#endif
    return opened;
}

OpenedBackend open_metal() {
    OpenedBackend opened;
    opened.name = "metal";
#if defined(TESSERA_TEST_HAS_METAL)
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::Metal;
    desc.validation = false;
    try {
        opened.device = metal::create_metal_device(desc);
    } catch (const std::exception&) {
        opened.device.reset();
        opened.unavailable_reason = "no Metal device could be created";
        return opened;
    }
    if (opened.device == nullptr || opened.device->backend() != rhi::Backend::Metal) {
        opened.device.reset();
        opened.unavailable_reason = "the Metal backend did not return a Metal device";
        return opened;
    }
    opened.profile = profile_for(*opened.device);
    // The MSL shader table is built only when the build embedded cross-compiled MSL. Without it a
    // pipeline cannot be created, so the profile says so instead of letting the pipeline check fail
    // with a confusing message.
    opened.profile.pipeline = metal::has_msl_shaders();
#else
    opened.unavailable_reason = "the Metal backend is not part of this build";
#endif
    return opened;
}

OpenedBackend open_d3d12() {
    OpenedBackend opened;
    opened.name = "d3d12";
#if defined(TESSERA_TEST_HAS_D3D12)
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::D3D12;
    desc.validation = false;
    try {
        opened.device = d3d12::create_d3d12_device(desc);
    } catch (const std::exception&) {
        opened.device.reset();
        opened.unavailable_reason = "no D3D12 device could be created";
        return opened;
    }
    if (opened.device == nullptr || opened.device->backend() != rhi::Backend::D3D12) {
        opened.device.reset();
        opened.unavailable_reason = "the D3D12 backend did not return a D3D12 device";
        return opened;
    }
    opened.profile = profile_for(*opened.device);
#else
    opened.unavailable_reason = "the D3D12 backend is not part of this build";
#endif
    return opened;
}

OpenedBackend open_d3d11() {
    OpenedBackend opened;
    opened.name = "d3d11";
#if defined(TESSERA_TEST_HAS_D3D11)
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::D3D11;
    desc.validation = false;
    try {
        opened.device = d3d11::create_d3d11_device(desc);
    } catch (const std::exception&) {
        opened.device.reset();
        opened.unavailable_reason = "no D3D11 device could be created";
        return opened;
    }
    if (opened.device == nullptr || opened.device->backend() != rhi::Backend::D3D11) {
        opened.device.reset();
        opened.unavailable_reason = "the D3D11 backend did not return a D3D11 device";
        return opened;
    }
    opened.profile = profile_for(*opened.device);
    // Without cross-compiled DXBC a pipeline cannot be created; say so instead of failing the
    // check.
    opened.profile.pipeline = !d3d11::d3d11_shader_ids().empty();
#else
    opened.unavailable_reason = "the D3D11 backend is not part of this build";
#endif
    return opened;
}

} // namespace

std::string_view backend_name(BackendChoice choice) {
    switch (choice) {
    case BackendChoice::Null:
        return "null";
    case BackendChoice::Vulkan:
        return "vulkan";
    case BackendChoice::WebGpu:
        return "webgpu";
    case BackendChoice::Metal:
        return "metal";
    case BackendChoice::D3D12:
        return "d3d12";
    case BackendChoice::D3D11:
        return "d3d11";
    case BackendChoice::Unknown:
        break;
    }
    return "unknown";
}

BackendChoice parse_backend(std::string_view name) {
    if (name == "null") {
        return BackendChoice::Null;
    }
    if (name == "vulkan") {
        return BackendChoice::Vulkan;
    }
    if (name == "webgpu") {
        return BackendChoice::WebGpu;
    }
    if (name == "metal") {
        return BackendChoice::Metal;
    }
    if (name == "d3d12") {
        return BackendChoice::D3D12;
    }
    if (name == "d3d11") {
        return BackendChoice::D3D11;
    }
    return BackendChoice::Unknown;
}

bool BackendProfile::has(Capability capability) const {
    switch (capability) {
    case Capability::Device:
        return device;
    case Capability::BufferReadback:
        return buffer_readback;
    case Capability::BufferBounds:
        return buffer_bounds;
    case Capability::RenderTarget:
        return render_target;
    case Capability::Texture:
        return texture;
    case Capability::Pipeline:
        return pipeline;
    case Capability::CommandList:
        return command_list;
    case Capability::DeviceStatus:
        return device_status;
    case Capability::GpuTimestamps:
        return gpu_timestamps;
    case Capability::StorageBuffer:
        return storage_buffer;
    }
    return false;
}

OpenedBackend open_backend(BackendChoice choice) {
    switch (choice) {
    case BackendChoice::Null:
        return open_null();
    case BackendChoice::Vulkan:
        return open_vulkan();
    case BackendChoice::WebGpu:
        return open_webgpu();
    case BackendChoice::Metal:
        return open_metal();
    case BackendChoice::D3D12:
        return open_d3d12();
    case BackendChoice::D3D11:
        return open_d3d11();
    case BackendChoice::Unknown:
        break;
    }
    OpenedBackend opened;
    opened.name = "unknown";
    opened.unavailable_reason = "the requested backend is not known";
    return opened;
}

rhi::PipelineDesc pipeline_template(rhi::Backend backend) {
#if defined(TESSERA_TEST_HAS_VULKAN)
    if (backend == rhi::Backend::Vulkan) {
        return vulkan::batched2d_pipeline_desc();
    }
#endif
    if (backend == rhi::Backend::Metal || backend == rhi::Backend::D3D12 ||
        backend == rhi::Backend::D3D11) {
        // Metal consumes MSL and D3D12 DXIL, so the same program is named by its manifest id rather
        // than by SPIR-V words (ADR-049: one logical program, one stable shader_id). The vertex
        // layout is still required: the MSL declares `[[stage_in]]` attributes by location, and
        // Metal rejects a pipeline whose descriptor omits an attribute the shader reads.
        rhi::PipelineDesc desc;
        desc.shader_id = rendering::gpu::kBatched2dShaderId;
        desc.vertex_layout.stride = rendering::gpu::kVertex2DStride;
        desc.vertex_layout.attributes = rendering::gpu::kVertex2DAttributes;
        desc.vertex_layout.attribute_count = rendering::gpu::kVertex2DAttributeCount;
        desc.color_format = rhi::TextureFormat::R8G8B8A8Unorm;
        desc.blend = rhi::BlendMode::Alpha;
        desc.push_constant_size = sizeof(rendering::gpu::Batched2DPushConstants);
        return desc;
    }
    static_cast<void>(backend);
    return rhi::PipelineDesc{};
}

bool fill_storage_probe_pipeline(rhi::Backend backend, rhi::PipelineDesc& desc) {
    // The null backend records the descriptor and rasterizes nothing, so it needs no program: the
    // structural half of the check is the recorded bind.
    if (backend == rhi::Backend::Null) {
        return true;
    }
#if defined(TESSERA_TEST_HAS_VULKAN)
    if (backend == rhi::Backend::Vulkan) {
        const rhi::PipelineDesc probe = vulkan::storage_probe_pipeline_desc(desc.color_format);
        desc.vertex_spirv = probe.vertex_spirv;
        desc.vertex_spirv_size = probe.vertex_spirv_size;
        desc.fragment_spirv = probe.fragment_spirv;
        desc.fragment_spirv_size = probe.fragment_spirv_size;
        desc.vertex_layout = probe.vertex_layout;
        desc.push_constant_size = probe.push_constant_size;
        return true;
    }
#else
    // Without the Vulkan backend there is no probe program to fill in, so `desc` is never read in
    // this configuration. Naming it keeps the parameter referenced there (MSVC C4100 is an error
    // under /WX, and this file builds in lanes that have no Vulkan backend).
    static_cast<void>(desc);
#endif
#if defined(TESSERA_TEST_HAS_D3D12)
    if (backend == rhi::Backend::D3D12) {
        // The same fullscreen triangle and record buffer program, from the DXIL table.
        desc.shader_id = "storage_probe";
        desc.vertex_layout = rhi::VertexBufferLayout{};
        desc.push_constant_size = 0;
        return true;
    }
#endif
#if defined(TESSERA_TEST_HAS_D3D11)
    if (backend == rhi::Backend::D3D11) {
        // The same fullscreen triangle and record buffer program, from the DXBC table.
        desc.shader_id = "storage_probe";
        desc.vertex_layout = rhi::VertexBufferLayout{};
        desc.push_constant_size = 0;
        return true;
    }
#endif
#if defined(TESSERA_TEST_HAS_METAL)
    if (backend == rhi::Backend::Metal) {
        // Metal consumes MSL, so the probe is a registry program named by id (the same fullscreen
        // vertex stage as glass_blur, no attributes, no push constants). A build without the
        // cross-compiled table has no probe: the check then skips rather than failing on a missing
        // program.
        if (metal::find_msl_program(metal::kStorageProbeShaderId) == nullptr) {
            return false;
        }
        desc.shader_id = metal::kStorageProbeShaderId;
        desc.vertex_layout = rhi::VertexBufferLayout{};
        desc.push_constant_size = 0;
        return true;
    }
#endif
    // WebGPU has its own conformance lane (Dawn) and no probe here; this is the honest answer for a
    // backend that reports the capability without a probe program.
    return false;
}

} // namespace tessera::tests::gpu::conformance
