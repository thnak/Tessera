// SPDX-License-Identifier: MIT
//
// RHI 1.35 (issue #1302) on a real Vulkan device. The interop extensions are Windows-only, so on
// this host the device reports the empty capability set and refuses an import cleanly (the issue's
// "no-extension run: caps report unsupported, nothing crashes"). The Windows lane compiles the
// interop path and this test then accepts the reported capability and a rejected fake handle;
// external_interop_tests.cpp imports real ones.

#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"

#if defined(TESSERA_TEST_HAS_VULKAN)
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#endif

#include <cstdint>
#include <exception>
#include <memory>

#if defined(TESSERA_TEST_HAS_VULKAN)
namespace {

using namespace tessera::rendering;

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "external_texture_backend: " << message << "\n";
        ++failures;
    }
}

#if !defined(_WIN32)
bool empty_caps(const rhi::ExternalTextureCaps& caps) {
    return !caps.d3d11_texture && !caps.d3d12_resource && !caps.bgra8 && !caps.rgba8 &&
           !caps.nv12 && !caps.nv12_split && !caps.p010 && !caps.p010_split &&
           !caps.nv12_sampling && !caps.fence_sync;
}
#endif

} // namespace
#endif

int main() {
#if defined(TESSERA_TEST_HAS_VULKAN)
    std::unique_ptr<rhi::Device> device;
    try {
        device = vulkan::create_vulkan_device(rhi::DeviceDesc{});
    } catch (const std::exception& error) {
        tessera::testing::out() << "external_texture_backend: skipped (" << error.what() << ")\n";
        return 0;
    }
    const rhi::ExternalTextureCaps caps = device->external_texture_caps();

    rhi::ExternalTextureDesc desc;
    desc.handle_type = rhi::ExternalHandleType::D3D11Texture;
    desc.handle = 1; // A value no producer owns: the import must reject it, never dereference it.
    desc.extent = {64, 64};
    desc.format = rhi::ExternalTextureFormat::Bgra8Unorm;

#if defined(_WIN32)
    // The Windows lane: the extensions may or may not be present, and either answer is valid. A
    // reported capability must reject a fake handle as Backend; an absent one as Unsupported.
    if (caps.d3d11_texture) {
        expect(caps.nv12 || caps.nv12_split || caps.p010 || caps.p010_split || !caps.nv12_sampling,
               "sampling is claimed only for an importable picture");
        expect(caps.adapter_luid != 0, "an importing device names its adapter");
        const auto imported = device->import_external_texture(desc);
        expect(!imported.has_value() && imported.error() == rhi::ExternalTextureError::Backend,
               "a fake shared handle is refused as Backend");
    } else {
        const auto imported = device->import_external_texture(desc);
        expect(!imported.has_value() && imported.error() == rhi::ExternalTextureError::Unsupported,
               "a device without the interop extensions reports Unsupported");
    }
#else
    expect(empty_caps(caps), "a non-Windows Vulkan device reports no external texture interop");
    const auto imported = device->import_external_texture(desc);
    expect(!imported.has_value() && imported.error() == rhi::ExternalTextureError::Unsupported,
           "an import without the interop extensions reports Unsupported");
#endif

    // The sampled-only rule is checked before the capability on every platform.
    rhi::ExternalTextureDesc write = desc;
    write.usage = rhi::ExternalTextureUsage::RenderTarget;
    const auto refused = device->import_external_texture(write);
    expect(!refused.has_value() && refused.error() == rhi::ExternalTextureError::SampledOnly,
           "a render-target import is refused as sampled-only");

    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "external_texture_backend: ok\n";
    return 0;
#else
    tessera::testing::out() << "external_texture_backend: skipped (no Vulkan backend)\n";
    return 0;
#endif
}
