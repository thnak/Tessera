// SPDX-License-Identifier: MIT
//
// Lavapipe goldens for the viewer renderer (ADR-099 section 6, slice 4): a PBR-lit sphere with
// a roughness ramp (shading numbers, 1-step tolerance), a textured quad (array indexing), and a
// BLEND quad over an opaque cube (sorted blend). Compared with tests/golden/gpu/viewer3d/*.png;
// regenerate only on a software device:
//
//   viewer3d_golden_tests --update-goldens
//
// Provenance and determinism follow draw3d_golden_tests: pixels are pinned only on a software
// rasterizer (ADR-009), a hardware device skips, and two renders of a scene must be byte-identical
// before either is compared. The ctest entry is registered on the lavapipe lane only
// (UNIX + a lavapipe manifest).

#include "tessera/harness/image_compare.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"
#include "viewer3d_render_support.hpp"
#include "viewer3d_scenes.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_VIEWER3D_GOLDEN_DIR
#error "TESSERA_VIEWER3D_GOLDEN_DIR must point at tests/golden/gpu/viewer3d"
#endif

namespace {

namespace rhi = tessera::rendering::rhi;
namespace scenes = tessera::tests::gpu::viewer3d;
using tessera::harness::CompareMode;
using tessera::harness::ComparePolicy;
using tessera::harness::RgbaImage;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "viewer3d_golden: " << message << "\n";
        ++failures;
    }
    return condition;
}

std::vector<std::uint8_t> read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in),
                                     std::istreambuf_iterator<char>());
}

bool write_file(const std::string& path, std::string_view bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return out.good();
}

bool channel_within(const std::vector<std::uint8_t>& pixels,
                    const std::vector<std::uint8_t>& baseline, std::uint8_t tolerance) {
    if (pixels.size() != baseline.size()) {
        return false;
    }
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        const int delta = static_cast<int>(pixels[i]) - static_cast<int>(baseline[i]);
        if (delta < -static_cast<int>(tolerance) || delta > static_cast<int>(tolerance)) {
            return false;
        }
    }
    return true;
}

void compare_or_update(const std::string& name, const std::vector<std::uint8_t>& pixels,
                       std::uint32_t size, bool update_goldens, std::uint8_t tolerance) {
    RgbaImage frame;
    frame.width = size;
    frame.height = size;
    frame.rgba = pixels;
    const std::string dir = TESSERA_VIEWER3D_GOLDEN_DIR;
    const std::string file = dir + "/" + name + ".png";
    if (update_goldens) {
        const auto png = tessera::harness::encode_png(frame);
        std::filesystem::create_directories(dir);
        const auto wrote =
            png.has_value() ? (write_file(file, *png) ? "the golden was written" : "write failed")
                            : "the frame encodes as PNG";
        expect(png.has_value() && wrote == std::string("the golden was written"),
               (name + ": " + wrote).c_str());
        if (png.has_value() && wrote == std::string("the golden was written")) {
            tessera::testing::out() << "viewer3d_golden: wrote " << file << "\n";
        }
        return;
    }
    const std::vector<std::uint8_t> bytes = read_file(file);
    const bool have_file = !bytes.empty();
    if (!expect(have_file, (name + ": the committed golden exists (" + file +
                            "); regenerate with --update-goldens on a software device")
                               .c_str())) {
        return;
    }
    const auto baseline =
        tessera::harness::decode_png(std::span<const std::uint8_t>(bytes.data(), bytes.size()));
    if (!expect(baseline.has_value() && baseline->width == size && baseline->height == size,
                (name + ": the golden decodes and has the scene extent").c_str())) {
        return;
    }
    if (tolerance == 0) {
        const auto result = tessera::harness::compare_images(CompareMode::Golden, frame, &*baseline,
                                                             ComparePolicy{0, 0.0});
        if (!expect(result.passed(), (name + ": bit-identical to the golden").c_str())) {
            tessera::testing::err()
                << "viewer3d_golden: " << name << " mismatched=" << result.diff.mismatched
                << " max_delta=" << result.diff.max_channel_delta << "\n";
        }
        return;
    }
    const bool close = channel_within(frame.rgba, baseline->rgba, tolerance);
    if (!expect(close, (name + ": within one 8-bit step per channel of the golden").c_str())) {
        std::size_t bad = 0;
        std::uint8_t worst = 0;
        for (std::size_t i = 0; i < frame.rgba.size(); ++i) {
            const int delta = static_cast<int>(frame.rgba[i]) - static_cast<int>(baseline->rgba[i]);
            const std::uint8_t adelta = static_cast<std::uint8_t>(delta < 0 ? -delta : delta);
            if (adelta > tolerance) {
                ++bad;
            }
            worst = adelta > worst ? adelta : worst;
        }
        tessera::testing::err() << "viewer3d_golden: " << name << " over=" << bad
                                << " worst=" << static_cast<int>(worst) << "\n";
    }
}

std::size_t distinct_colours(const std::vector<std::uint8_t>& pixels) {
    std::vector<std::uint32_t> seen;
    for (std::size_t i = 0; i + 3 < pixels.size(); i += 4) {
        const std::uint32_t packed = (static_cast<std::uint32_t>(pixels[i]) << 24) |
                                     (static_cast<std::uint32_t>(pixels[i + 1]) << 16) |
                                     (static_cast<std::uint32_t>(pixels[i + 2]) << 8) |
                                     pixels[i + 3];
        if (std::find(seen.begin(), seen.end(), packed) == seen.end()) {
            seen.push_back(packed);
        }
    }
    return seen.size();
}

} // namespace

int main(int argc, char** argv) {
    bool update_goldens = false;
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == "--update-goldens") {
            update_goldens = true;
            continue;
        }
        tessera::testing::err() << "viewer3d_golden: unknown argument " << argv[index] << "\n";
        return 2;
    }

    std::unique_ptr<rhi::Device> device;
    try {
        rhi::DeviceDesc device_desc;
        device_desc.backend = rhi::Backend::Vulkan;
        device_desc.validation = true;
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "viewer3d_golden: skipped (no Vulkan device: " << error.what()
                                << ")\n";
        return 0;
    }
    const auto info = tessera::rendering::vulkan::device_info(*device);
    if (!info || !info->software()) {
        tessera::testing::out()
            << "viewer3d_golden: skipped (no software Vulkan device on this host"
            << (info ? ": " + info->describe() : std::string()) << ")\n";
        return 0;
    }
    tessera::testing::out() << "viewer3d_golden: device " << info->describe() << "\n";

    constexpr std::uint32_t kSize = scenes::kSceneSize;
    const scenes::Mat4 view_projection = scenes::scene_view_projection();

    try {
        // --- PBR sphere with roughness ramp: shading numbers --------------------------------
        scenes::Model sphere = scenes::make_sphere(1.0F);
        scenes::apply_roughness_ramp(sphere, 4);
        const std::vector<std::uint8_t> sphere_pixels =
            scenes::render_model(*device, sphere, view_projection, kSize);
        const std::vector<std::uint8_t> sphere_again =
            scenes::render_model(*device, sphere, view_projection, kSize);
        expect(sphere_pixels == sphere_again, "sphere: two renders are byte-identical");
        expect(distinct_colours(sphere_pixels) > 16,
               "sphere: the ramp shades across more than 16 colours");
        compare_or_update("sphere_pbr", sphere_pixels, kSize, update_goldens, 1);

        // --- Textured quad: texture-array indexing ------------------------------------------
        scenes::Model quad;
        quad.vertices = {{{-1, -1, 0}, {0, 0, 1}, {0, 0}},
                         {{1, -1, 0}, {0, 0, 1}, {1, 0}},
                         {{1, 1, 0}, {0, 0, 1}, {1, 1}},
                         {{-1, 1, 0}, {0, 0, 1}, {0, 1}}};
        quad.indices = {0, 1, 2, 0, 2, 3};
        tessera::ui::viewer3d::DrawItem quad_draw;
        quad_draw.vertex_count = 4;
        quad_draw.index_count = 6;
        quad_draw.material = 0;
        quad_draw.bounds_center = {0.0F, 0.0F, 0.0F};
        quad_draw.bounds_half = {1.0F, 1.0F, 0.0F};
        quad.draws = {quad_draw};
        tessera::ui::viewer3d::Material quad_mat;
        quad_mat.base_color_factor[0] = 1.0F;
        quad_mat.base_color_factor[1] = 1.0F;
        quad_mat.base_color_factor[2] = 1.0F;
        quad_mat.base_color.image = 0;
        quad.draws[0].material = 0;
        quad.materials = {quad_mat};
        tessera::ui::viewer3d::DecodedModelImage checker;
        checker.width = 2;
        checker.height = 2;
        checker.rgba = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
        quad.images = {checker};
        const std::vector<std::uint8_t> quad_pixels =
            scenes::render_model(*device, quad, view_projection, kSize);
        expect(distinct_colours(quad_pixels) >= 4, "textured quad: the checker shows its colours");
        compare_or_update("textured_quad", quad_pixels, kSize, update_goldens, 0);

        // --- BLEND quad over opaque cube: sorted blend after opaque --------------------------
        scenes::Model layered;
        layered.vertices = quad.vertices;
        layered.indices = quad.indices;
        tessera::ui::viewer3d::DrawItem back = quad_draw;
        back.material = 0;
        tessera::ui::viewer3d::DrawItem front = quad_draw;
        front.material = 1;
        for (auto& vertex : layered.vertices) {
            vertex.position[2] = -0.5F;
        }
        layered.draws = {back, front};
        tessera::ui::viewer3d::Material opaque_mat;
        opaque_mat.base_color_factor[0] = 0.2F;
        opaque_mat.base_color_factor[1] = 0.4F;
        opaque_mat.base_color_factor[2] = 0.9F;
        tessera::ui::viewer3d::Material blend_mat;
        blend_mat.base_color_factor[0] = 1.0F;
        blend_mat.base_color_factor[1] = 1.0F;
        blend_mat.base_color_factor[2] = 1.0F;
        blend_mat.base_color_factor[3] = 0.5F;
        blend_mat.alpha_mode = tessera::ui::viewer3d::AlphaMode::Blend;
        layered.materials = {opaque_mat, blend_mat};
        const std::vector<std::uint8_t> layered_pixels =
            scenes::render_model(*device, layered, view_projection, kSize);
        compare_or_update("blend_sorted", layered_pixels, kSize, update_goldens, 1);
    } catch (const std::exception& error) {
        tessera::testing::err() << "viewer3d_golden: unexpected exception: " << error.what()
                                << "\n";
        return 3;
    }
    expect(tessera::rendering::vulkan::validation_message_count() == 0,
           "the run produced no validation messages");
    if (failures != 0) {
        tessera::testing::err() << "viewer3d_golden: failed\n";
        return 1;
    }
    tessera::testing::out() << "viewer3d_golden: ok\n";
    return 0;
}
