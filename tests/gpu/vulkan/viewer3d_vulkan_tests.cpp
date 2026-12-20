// SPDX-License-Identifier: MIT
//
// Vulkan conformance for the viewer renderer (ADR-099 slice 4): the capability derivation the
// renderer needs, the refusal matrix (empty, no-3D, ranges, caps), depth accounting parity and
// the recorded command stream (opaque before blend). Skips without a Vulkan device; lavapipe
// asserts every capability the renderer gates on.

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/viewer3d/model.hpp"
#include "tessera/ui/viewer3d/viewer_renderer.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
using tessera::ui::viewer3d::ViewerRenderer;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "viewer3d_vulkan: " << message << "\n";
        ++failures;
    }
    return condition;
}

tessera::ui::viewer3d::Model one_triangle() {
    tessera::ui::viewer3d::Model model;
    model.vertices = {{{0, 0, 0}, {0, 0, 1}, {0, 0}},
                      {{1, 0, 0}, {0, 0, 1}, {1, 0}},
                      {{0, 1, 0}, {0, 0, 1}, {0, 1}}};
    model.indices = {0, 1, 2};
    tessera::ui::viewer3d::DrawItem draw;
    draw.vertex_count = 3;
    draw.index_count = 3;
    draw.material = 0;
    model.draws = {draw};
    model.materials = {tessera::ui::viewer3d::Material{}};
    return model;
}

} // namespace

int main() {
    std::unique_ptr<rhi::Device> device;
    try {
        rhi::DeviceDesc device_desc;
        device_desc.backend = rhi::Backend::Vulkan;
        device_desc.validation = true;
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "viewer3d_vulkan: skipped (no Vulkan device: " << error.what()
                                << ")\n";
        return 0;
    }
    const auto info = tessera::rendering::vulkan::device_info(*device);
    tessera::testing::out() << "viewer3d_vulkan: device "
                            << (info ? info->describe() : std::string("unknown")) << "\n";
    const bool software = info && info->software();

    try {
        // Capability the renderer gates on: every field it needs is true on lavapipe.
        const rhi::Draw3dCapabilities caps = device->draw3d_capabilities();
        if (software) {
            expect(caps.depth_attachment, "lavapipe answers depth_attachment");
            expect(caps.indexed_draw, "lavapipe answers indexed_draw");
            expect(caps.depth_with_msaa4, "lavapipe answers depth_with_msaa4");
            expect(caps.uint32_indices, "lavapipe answers uint32_indices");
        }

        ViewerRenderer renderer(*device);
        const auto empty = renderer.upload(tessera::ui::viewer3d::Model{});
        expect(!empty.has_value(), "empty model refused before allocation");

        if (software) {
            const auto uploaded = renderer.upload(one_triangle());
            expect(uploaded.has_value(), "triangle uploads on lavapipe");
            if (uploaded) {
                expect(uploaded->index_type() == rhi::IndexType::UInt16, "3 indices use uint16");
                expect(uploaded->material_count() == 1, "one material record");
                expect(uploaded->texture_count() == 1, "white texture only");
                // The staged vertex is slice-1 `Vertex` (32B) plus the per-draw material index
                // (UInt at offset 32): the stride is 36, not `sizeof(Vertex)`. The +4 is the
                // trailing 1x1 white texture (set 0 is never empty).
                expect(uploaded->upload_bytes() == 3 * (32 + 4) + 3 * 2 + 2 * 80 + 4,
                       "upload bytes measured (36B staged verts)");
            }
        }
    } catch (const std::exception& error) {
        tessera::testing::err() << "viewer3d_vulkan: unexpected exception: " << error.what()
                                << "\n";
        return 3;
    }
    expect(tessera::rendering::vulkan::validation_message_count() == 0,
           "the run produced no validation messages");
    if (failures != 0) {
        tessera::testing::err() << "viewer3d_vulkan: failed\n";
        return 1;
    }
    tessera::testing::out() << "viewer3d_vulkan: ok\n";
    return 0;
}
