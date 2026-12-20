// SPDX-License-Identifier: MIT

#include "parity_backend.hpp"
#include "tessera/rendering/null/null_device.hpp"

#if defined(TESSERA_TEST_HAS_D3D12)
#include "tessera/rendering/d3d12/d3d12_device.hpp"
#endif
#if defined(TESSERA_TEST_HAS_D3D11)
#include "tessera/rendering/d3d11/d3d11_device.hpp"
#endif
#if defined(TESSERA_TEST_HAS_D3D12) || defined(TESSERA_TEST_HAS_D3D11)
#include "tessera/rendering/gpu/glass_blur.hpp"
#include "tessera/rendering/gpu/shader_ids.hpp"
#include "tessera/rendering/gpu/vertex2d.hpp"
#endif
#if defined(TESSERA_TEST_HAS_METAL)
#include "tessera/rendering/metal/metal_device.hpp"
#include "tessera/rendering/metal/metal_pipeline_desc.hpp"
#include "tessera/rendering/metal/metal_shader_registry.hpp"
#endif
#if defined(TESSERA_TEST_HAS_VULKAN)
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#endif

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <string>
#include <utility>

namespace tessera::tests::gpu::backends {
namespace {

using namespace tessera::rendering;

std::string env_value(const char* name) {
#if defined(_MSC_VER)
    // std::getenv is deprecated by MSVC (/WX is on); _dupenv_s is the documented replacement and
    // also makes the missing-variable case explicit.
    char* buffer = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&buffer, &size, name) != 0 || buffer == nullptr) {
        return std::string();
    }
    std::string value(buffer);
    std::free(buffer);
    return value;
#else
    const char* value = std::getenv(name);
    return value == nullptr ? std::string() : std::string(value);
#endif
}

bool is_lavapipe_manifest(std::string_view entry) noexcept {
    return entry.find("lvp_icd") != std::string_view::npos ||
           entry.find("lavapipe") != std::string_view::npos;
}

OpenedArm unavailable(Arm arm, std::string reason) {
    OpenedArm opened;
    opened.arm = arm;
    opened.name = std::string(arm_name(arm));
    opened.unavailable_reason = std::move(reason);
    return opened;
}

OpenedArm open_null() {
    OpenedArm opened;
    opened.arm = Arm::Null;
    opened.name = "null";
    opened.structure_only = true;
    opened.device = null::create_null_device(rhi::DeviceDesc{});
    if (opened.device == nullptr || opened.device->backend() != rhi::Backend::Null) {
        return unavailable(Arm::Null, "the null backend did not return a null device");
    }
    return opened;
}

OpenedArm open_lavapipe() {
    OpenedArm opened;
    opened.arm = Arm::Lavapipe;
    opened.name = "lavapipe";
#if defined(TESSERA_TEST_HAS_VULKAN)
    if (!process_selects_lavapipe()) {
        return unavailable(Arm::Lavapipe,
                           "the lavapipe software Vulkan driver is not selected (set "
                           "VK_ICD_FILENAMES to lvp_icd.*.json)");
    }
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::Vulkan;
    desc.validation = false;
    try {
        opened.device = vulkan::create_vulkan_device(desc);
    } catch (const std::exception&) {
        opened.device.reset();
        return unavailable(Arm::Lavapipe, "no lavapipe device could be created");
    }
    if (opened.device == nullptr || opened.device->backend() != rhi::Backend::Vulkan) {
        opened.device.reset();
        return unavailable(Arm::Lavapipe, "the Vulkan backend did not return a Vulkan device");
    }
#else
    return unavailable(Arm::Lavapipe, "the Vulkan backend is not part of this build");
#endif
    return opened;
}

OpenedArm open_vulkan() {
    OpenedArm opened;
    opened.arm = Arm::Vulkan;
    opened.name = "vulkan";
#if defined(TESSERA_TEST_HAS_VULKAN)
    if (process_selects_lavapipe()) {
        return unavailable(Arm::Vulkan,
                           "this process's Vulkan device is the lavapipe reference, not a second "
                           "device to compare against");
    }
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::Vulkan;
    desc.validation = false;
    try {
        opened.device = vulkan::create_vulkan_device(desc);
    } catch (const std::exception&) {
        opened.device.reset();
        return unavailable(Arm::Vulkan, "no Vulkan device could be created");
    }
    if (opened.device == nullptr || opened.device->backend() != rhi::Backend::Vulkan) {
        opened.device.reset();
        return unavailable(Arm::Vulkan, "the Vulkan backend did not return a Vulkan device");
    }
#else
    return unavailable(Arm::Vulkan, "the Vulkan backend is not part of this build");
#endif
    return opened;
}

OpenedArm open_webgpu() {
#if defined(TESSERA_TEST_HAS_WEBGPU)
    return unavailable(Arm::WebGpu,
                       "the WebGPU backend needs a host-provided WGPUDevice; this headless harness "
                       "has none");
#else
    return unavailable(Arm::WebGpu, "the WebGPU backend is not part of this build");
#endif
}

OpenedArm open_metal() {
    OpenedArm opened;
    opened.arm = Arm::Metal;
    opened.name = "metal";
#if defined(TESSERA_TEST_HAS_METAL)
    if (!metal::has_msl_shaders()) {
        return unavailable(Arm::Metal, "the MSL table is empty (TESSERA_SHADER_CROSS=OFF)");
    }
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::Metal;
    try {
        opened.device = metal::create_metal_device(desc);
    } catch (const std::exception&) {
        opened.device.reset();
        return unavailable(Arm::Metal, "no Metal device could be created");
    }
    if (opened.device == nullptr || opened.device->backend() != rhi::Backend::Metal) {
        opened.device.reset();
        return unavailable(Arm::Metal, "the Metal backend did not return a Metal device");
    }
#else
    return unavailable(Arm::Metal, "the Metal backend is not part of this build");
#endif
    return opened;
}

OpenedArm open_d3d12() {
    OpenedArm opened;
    opened.arm = Arm::D3D12;
    opened.name = "d3d12";
#if defined(TESSERA_TEST_HAS_D3D12)
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::D3D12;
    desc.validation = false;
    try {
        opened.device = d3d12::create_d3d12_device(desc);
    } catch (const std::exception&) {
        opened.device.reset();
        return unavailable(Arm::D3D12, "no D3D12 device could be created");
    }
    if (opened.device == nullptr || opened.device->backend() != rhi::Backend::D3D12) {
        opened.device.reset();
        return unavailable(Arm::D3D12, "the D3D12 backend did not return a D3D12 device");
    }
#else
    return unavailable(Arm::D3D12, "the D3D12 backend is not part of this build");
#endif
    return opened;
}

OpenedArm open_d3d11() {
    OpenedArm opened;
    opened.arm = Arm::D3D11;
    opened.name = "d3d11";
#if defined(TESSERA_TEST_HAS_D3D11)
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::D3D11;
    desc.validation = false;
    try {
        opened.device = d3d11::create_d3d11_device(desc);
    } catch (const std::exception&) {
        opened.device.reset();
        return unavailable(Arm::D3D11, "no D3D11 device could be created");
    }
    if (opened.device == nullptr || opened.device->backend() != rhi::Backend::D3D11) {
        opened.device.reset();
        return unavailable(Arm::D3D11, "the D3D11 backend did not return a D3D11 device");
    }
    if (d3d11::d3d11_shader_ids().empty()) {
        opened.device.reset();
        return unavailable(Arm::D3D11, "the D3D11 backend was built without DXBC shaders");
    }
#else
    return unavailable(Arm::D3D11, "the D3D11 backend is not part of this build");
#endif
    return opened;
}

} // namespace

std::string_view arm_name(Arm arm) noexcept {
    switch (arm) {
    case Arm::Null:
        return "null";
    case Arm::Lavapipe:
        return "lavapipe";
    case Arm::Vulkan:
        return "vulkan";
    case Arm::WebGpu:
        return "webgpu";
    case Arm::Metal:
        return "metal";
    case Arm::D3D12:
        return "d3d12";
    case Arm::D3D11:
        return "d3d11";
    }
    return "unknown";
}

std::vector<Arm> parity_arms() {
    return {Arm::Lavapipe, Arm::Vulkan, Arm::WebGpu, Arm::Metal, Arm::D3D12, Arm::D3D11, Arm::Null};
}

OpenedArm open_arm(Arm arm) {
    switch (arm) {
    case Arm::Null:
        return open_null();
    case Arm::Lavapipe:
        return open_lavapipe();
    case Arm::Vulkan:
        return open_vulkan();
    case Arm::WebGpu:
        return open_webgpu();
    case Arm::Metal:
        return open_metal();
    case Arm::D3D12:
        return open_d3d12();
    case Arm::D3D11:
        return open_d3d11();
    }
    return unavailable(arm, "the requested backend arm is not known");
}

bool selects_only_lavapipe(std::string_view icd_filenames) noexcept {
    if (icd_filenames.empty()) {
        return false;
    }
#if defined(_WIN32)
    constexpr char kSeparator = ';';
#else
    constexpr char kSeparator = ':';
#endif
    std::size_t begin = 0;
    bool any = false;
    while (begin <= icd_filenames.size()) {
        const std::size_t end = icd_filenames.find(kSeparator, begin);
        const std::string_view entry = icd_filenames.substr(
            begin, end == std::string_view::npos ? std::string_view::npos : end - begin);
        if (!entry.empty()) {
            any = true;
            if (!is_lavapipe_manifest(entry)) {
                return false;
            }
        }
        if (end == std::string_view::npos) {
            break;
        }
        begin = end + 1;
    }
    return any;
}

bool process_selects_lavapipe() noexcept {
    std::string icd = env_value("VK_ICD_FILENAMES");
    if (icd.empty()) {
        icd = env_value("VK_DRIVER_FILES");
    }
    return selects_only_lavapipe(icd);
}

rhi::PipelineDesc pipeline_for(const OpenedArm& arm) {
#if defined(TESSERA_TEST_HAS_VULKAN)
    if ((arm.arm == Arm::Vulkan || arm.arm == Arm::Lavapipe) && arm.device != nullptr &&
        arm.device->backend() == rhi::Backend::Vulkan) {
        return vulkan::batched2d_pipeline_desc();
    }
#endif
#if defined(TESSERA_TEST_HAS_METAL)
    if (arm.arm == Arm::Metal && arm.device != nullptr &&
        arm.device->backend() == rhi::Backend::Metal) {
        return metal::batched2d_pipeline_desc();
    }
#endif
#if defined(TESSERA_TEST_HAS_D3D12)
    if (arm.arm == Arm::D3D12 && arm.device != nullptr &&
        arm.device->backend() == rhi::Backend::D3D12) {
        // D3D12 resolves the program by id from its DXIL table; the layout is the same one the
        // Vulkan fixture declares (the push block is sized for the glass program, see
        // batched2d_pipeline.cpp).
        rhi::PipelineDesc desc;
        desc.shader_id = rendering::gpu::kBatched2dShaderId;
        desc.vertex_layout.stride = rendering::gpu::kVertex2DStride;
        desc.vertex_layout.attributes = rendering::gpu::kVertex2DAttributes;
        desc.vertex_layout.attribute_count = rendering::gpu::kVertex2DAttributeCount;
        desc.color_format = rhi::TextureFormat::R8G8B8A8Unorm;
        desc.blend = rhi::BlendMode::Alpha;
        desc.push_constant_size =
            static_cast<std::uint32_t>(std::max(sizeof(rendering::gpu::Batched2DPushConstants),
                                                sizeof(rendering::gpu::GlassPushConstants)));
        desc.storage_buffer = true;
        return desc;
    }
#endif
#if defined(TESSERA_TEST_HAS_D3D11)
    if (arm.arm == Arm::D3D11 && arm.device != nullptr &&
        arm.device->backend() == rhi::Backend::D3D11) {
        // The same program-by-id layout as D3D12; the push block is sized for the glass program.
        rhi::PipelineDesc desc;
        desc.shader_id = rendering::gpu::kBatched2dShaderId;
        desc.vertex_layout.stride = rendering::gpu::kVertex2DStride;
        desc.vertex_layout.attributes = rendering::gpu::kVertex2DAttributes;
        desc.vertex_layout.attribute_count = rendering::gpu::kVertex2DAttributeCount;
        desc.color_format = rhi::TextureFormat::R8G8B8A8Unorm;
        desc.blend = rhi::BlendMode::Alpha;
        desc.push_constant_size =
            static_cast<std::uint32_t>(std::max(sizeof(rendering::gpu::Batched2DPushConstants),
                                                sizeof(rendering::gpu::GlassPushConstants)));
        desc.storage_buffer = true;
        return desc;
    }
#endif
    static_cast<void>(arm);
    return rhi::PipelineDesc{};
}

} // namespace tessera::tests::gpu::backends
