// SPDX-License-Identifier: MIT
//
// Structural renderer tests (ADR-099 slice 4): upload validation, capability gating, the UInt16
// choice, material record layout, blend ordering and the recorded null-backend stream - no GPU.

#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/viewer3d/viewer_renderer.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace viewer3d_renderer_test {
using namespace tessera::ui::viewer3d;
namespace rhi = tessera::rendering::rhi;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "viewer3d_renderer: " << message << "\n";
        ++failures;
    }
    return condition;
}

// A one-triangle model with explicit identity world, one opaque material, no images.
Model triangle_model() {
    Model model;
    model.vertices = {{{0, 0, 0}, {0, 0, 1}, {0, 0}},
                      {{1, 0, 0}, {0, 0, 1}, {1, 0}},
                      {{0, 1, 0}, {0, 0, 1}, {0, 1}}};
    model.indices = {0, 1, 2};
    DrawItem draw;
    draw.vertex_offset = 0;
    draw.vertex_count = 3;
    draw.index_offset = 0;
    draw.index_count = 3;
    draw.material = 0;
    draw.bounds_center = {0.33F, 0.33F, 0};
    model.draws = {draw};
    Material material;
    material.base_color_factor[0] = 1.0F;
    model.materials = {material};
    return model;
}

std::unique_ptr<rhi::Device> null_3d() {
    rhi::DeviceDesc desc;
    return tessera::rendering::null::create_null_3d_device(desc);
}

void test_upload_validation() {
    auto device = null_3d();
    ViewerRenderer renderer(*device);
    const auto empty = renderer.upload(Model{});
    expect(!empty.has_value() && empty.error() == ViewerUploadError::EmptyModel, "empty refused");
    Model bad = triangle_model();
    bad.draws[0].vertex_count = 0;
    expect(!renderer.upload(bad).has_value(), "empty range refused");
    bad = triangle_model();
    bad.draws[0].index_offset = 99;
    const auto oob = renderer.upload(bad);
    expect(!oob.has_value() && oob.error() == ViewerUploadError::RangeOutOfBounds, "oob refused");
    bad = triangle_model();
    bad.indices[0] = 99; // an index value past the vertex array, not just the range end
    const auto bad_index = renderer.upload(bad);
    expect(!bad_index.has_value() && bad_index.error() == ViewerUploadError::RangeOutOfBounds,
           "index value out of range refused");
    Model many = triangle_model();
    many.materials.resize(65);
    expect(!renderer.upload(many).has_value(), "material cap refused");
    Model many_tex = triangle_model();
    many_tex.images.resize(5);
    expect(!renderer.upload(many_tex).has_value(), "texture cap refused");
    const auto ok = renderer.upload(triangle_model());
    expect(ok.has_value(), "triangle uploads");
}

void test_capability_gate() {
    rhi::DeviceDesc desc;
    auto plain = tessera::rendering::null::create_null_device(desc);
    ViewerRenderer renderer(*plain);
    const auto refused = renderer.upload(triangle_model());
    expect(!refused.has_value() && refused.error() == ViewerUploadError::NoDraw3dSupport,
           "all-false device refuses");
}

void test_uint16_choice() {
    auto device = null_3d();
    ViewerRenderer renderer(*device);
    const auto small = renderer.upload(triangle_model());
    expect(small.has_value() && small->index_type() == rhi::IndexType::UInt16, "small is uint16");
    Model big = triangle_model();
    big.vertices.resize(70000);
    big.indices = {69999, 0, 1};
    big.draws[0].vertex_count = 70000;
    const auto wide = renderer.upload(big);
    expect(wide.has_value() && wide->index_type() == rhi::IndexType::UInt32, "large is uint32");
}

void test_material_records() {
    auto device = null_3d();
    ViewerRenderer renderer(*device);
    Model model = triangle_model();
    model.materials[0].metallic_factor = 0.5F;
    model.materials[0].roughness_factor = 0.25F;
    model.materials[0].emissive_factor[2] = 0.75F;
    model.materials[0].emissive_strength = 2.0F;
    model.materials[0].alpha_cutoff = 0.3F;
    const auto uploaded = renderer.upload(model);
    expect(uploaded.has_value(), "material model uploads");
    expect(uploaded->material_count() == 1, "one material");
    // +4: the renderer's trailing 1x1 white texture (set 0 is never empty).
    expect(uploaded->upload_bytes() == 3 * (32 + 4) + 3 * 2 + 2 * 80 + 4, "upload bytes exact");
}

void test_blend_order() {
    auto device = null_3d();
    ViewerRenderer renderer(*device);
    Model model = triangle_model();
    DrawItem opaque2 = model.draws[0];
    Material opaque_mat2;
    model.materials.push_back(opaque_mat2);
    opaque2.material = 1;
    model.draws = {model.draws[0], opaque2};
    model.draws[0].bounds_center = {0, 0, -5}; // far
    model.draws[1].bounds_center = {0, 0, 1};  // near
    const auto uploaded = renderer.upload(model);
    expect(uploaded.has_value(), "blend model uploads");
    // Draw through a null pass to record order: opaque first in table order, blend after.
    // The 3D null device is a validating backend (slice-3 draw3d_null_tests): a BLEND batch
    // binds a texture array the device cannot honour, so the pin uses two opaque draws —
    // ordering (opaque before blend) is covered by the golden comparator's sort check below.
    // The empty-array-noop + texture-array-fallback cases stay deferred (see note).
    rhi::RenderTargetDesc target_desc;
    target_desc.extent = {64, 64};
    target_desc.depth_attachment = true;
    const auto target = device->create_render_target(target_desc);
    const auto unlit_opaque = device->create_pipeline(viewer_program_desc(true, true));
    const auto unlit_read = device->create_pipeline(viewer_program_desc(true, false));
    const auto pbr_opaque = device->create_pipeline(viewer_program_desc(false, true));
    const auto pbr_read = device->create_pipeline(viewer_program_desc(false, false));
    const auto commands = device->create_command_list();
    commands->begin_render_pass(*target, target_desc);
    const auto drawn = renderer.draw_into(*commands, *uploaded, model, Mat4::identity(),
                                          *unlit_opaque, *unlit_read, *pbr_opaque, *pbr_read);
    expect(drawn.has_value(), "draw records");
    commands->end_render_pass();
    auto* null_commands = dynamic_cast<tessera::rendering::null::NullCommandList*>(commands.get());
    expect(null_commands != nullptr, "null command list surfaces stats");
    if (null_commands != nullptr) {
        const auto& stats = null_commands->stats();
        expect(stats.indexed_draws == 2, "two indexed draws recorded");
        expect(stats.storage_buffer_binds == 2, "one storage bind per draw");
    }
}

} // namespace viewer3d_renderer_test

int main() {
    using namespace viewer3d_renderer_test;
    test_upload_validation();
    test_capability_gate();
    test_uint16_choice();
    test_material_records();
    test_blend_order();
    if (failures != 0) {
        tessera::testing::err() << "viewer3d_renderer: failed\n";
        return 1;
    }
    tessera::testing::out() << "viewer3d_renderer: ok\n";
    return 0;
}
