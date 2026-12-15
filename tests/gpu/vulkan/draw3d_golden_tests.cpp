// SPDX-License-Identifier: MIT
//
// Lavapipe goldens for draw 3D (ADR-099 section 6, slice 3): a per-face-coloured cube (handedness,
// winding, culling, Y-flip), two overlapping quads drawn in both orders (depth order independence)
// and a rotated cube at 1x vs 4x MSAA (edge-only differences). Compared bit for bit with
// tests/golden/gpu/draw3d/<scene>.png; regenerate only on a software device:
//
//   draw3d_golden_tests --update-goldens
//
// Provenance and determinism follow path_raster_golden_tests: pixels are pinned only on a
// software rasterizer (ADR-009), a hardware device skips, and two renders of a scene must be
// byte-identical before either is compared. The ctest entry is registered on the lavapipe lane
// only (UNIX + a lavapipe manifest).

#include "draw3d_render_support.hpp"
#include "draw3d_scenes.hpp"
#include "tessera/harness/image_compare.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"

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

#ifndef TESSERA_DRAW3D_GOLDEN_DIR
#error "TESSERA_DRAW3D_GOLDEN_DIR must point at tests/golden/gpu/draw3d"
#endif

namespace {

namespace rhi = tessera::rendering::rhi;
namespace scenes = tessera::tests::gpu::draw3d;
using tessera::harness::CompareMode;
using tessera::harness::ComparePolicy;
using tessera::harness::RgbaImage;

int failures = 0;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "draw3d_golden: " << message << "\n";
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

bool pixel_is(const std::vector<std::uint8_t>& pixels, std::uint32_t size, std::uint32_t x,
              std::uint32_t y, const std::array<std::uint8_t, 4>& expected) {
    const std::size_t offset = (static_cast<std::size_t>(y) * size + x) * 4U;
    return pixels[offset] == expected[0] && pixels[offset + 1] == expected[1] &&
           pixels[offset + 2] == expected[2] && pixels[offset + 3] == expected[3];
}

std::size_t count_pixels(const std::vector<std::uint8_t>& pixels,
                         const std::array<std::uint8_t, 4>& color) {
    std::size_t count = 0;
    for (std::size_t i = 0; i + 3 < pixels.size(); i += 4) {
        if (pixels[i] == color[0] && pixels[i + 1] == color[1] && pixels[i + 2] == color[2] &&
            pixels[i + 3] == color[3]) {
            ++count;
        }
    }
    return count;
}

void compare_or_update(const std::string& name, const std::vector<std::uint8_t>& pixels,
                       std::uint32_t size, bool update_goldens) {
    RgbaImage frame;
    frame.width = size;
    frame.height = size;
    frame.rgba = pixels;
    const std::string dir = TESSERA_DRAW3D_GOLDEN_DIR;
    const std::string file = dir + "/" + name + ".png";
    if (update_goldens) {
        const auto png = tessera::harness::encode_png(frame);
        std::filesystem::create_directories(dir);
        if (expect(png.has_value(), name + ": the frame encodes as PNG") &&
            expect(write_file(file, *png), name + ": the golden was written")) {
            tessera::testing::out() << "draw3d_golden: wrote " << file << "\n";
        }
        return;
    }
    const std::vector<std::uint8_t> bytes = read_file(file);
    if (!expect(!bytes.empty(), name + ": the committed golden exists (" + file +
                                    "); regenerate with --update-goldens on a software device")) {
        return;
    }
    const auto baseline = tessera::harness::decode_png(bytes);
    if (!expect(baseline.has_value() && baseline->width == size && baseline->height == size,
                name + ": the golden decodes and has the scene extent")) {
        return;
    }
    const auto result = tessera::harness::compare_images(CompareMode::Golden, frame, &*baseline,
                                                         ComparePolicy{0, 0.0});
    if (!expect(result.passed(), name + ": bit-identical to the golden")) {
        tessera::testing::err() << "draw3d_golden: " << name
                                << " mismatched=" << result.diff.mismatched
                                << " max_delta=" << result.diff.max_channel_delta << "\n";
    }
}

} // namespace

int main(int argc, char** argv) {
    bool update_goldens = false;
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == "--update-goldens") {
            update_goldens = true;
            continue;
        }
        tessera::testing::err() << "draw3d_golden: unknown argument " << argv[index] << "\n";
        return 2;
    }

    std::unique_ptr<rhi::Device> device;
    try {
        rhi::DeviceDesc device_desc;
        device_desc.backend = rhi::Backend::Vulkan;
        device_desc.validation = true;
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "draw3d_golden: skipped (no Vulkan device: " << error.what()
                                << ")\n";
        return 0;
    }
    const auto info = tessera::rendering::vulkan::device_info(*device);
    if (!info || !info->software()) {
        tessera::testing::out() << "draw3d_golden: skipped (no software Vulkan device on this host"
                                << (info ? ": " + info->describe() : std::string()) << ")\n";
        return 0;
    }
    tessera::testing::out() << "draw3d_golden: device " << info->describe() << "\n";

    constexpr std::uint32_t kSize = scenes::kSceneSize;
    constexpr std::array<std::uint8_t, 4> kRed = {255, 0, 0, 255};
    constexpr std::array<std::uint8_t, 4> kGreen = {0, 255, 0, 255};
    constexpr std::array<std::uint8_t, 4> kBlue = {0, 0, 255, 255};
    constexpr std::array<std::uint8_t, 4> kYellow = {255, 255, 0, 255};
    constexpr std::array<std::uint8_t, 4> kCyan = {0, 255, 255, 255};
    constexpr std::array<std::uint8_t, 4> kMagenta = {255, 0, 255, 255};
    constexpr std::array<std::uint8_t, 4> kBlack = {0, 0, 0, 255};

    try {
        // --- Per-face cube: handedness, winding, back-face culling and the Y flip ---------------
        const scenes::Scene cube = scenes::make_cube();
        const std::vector<std::uint8_t> cube_pixels =
            scenes::render_scenes(*device, {&cube}, 1, kSize);
        const std::vector<std::uint8_t> cube_pixels_again =
            scenes::render_scenes(*device, {&cube}, 1, kSize);
        expect(cube_pixels == cube_pixels_again, "cube: two renders are byte-identical");
        // Centre of the frame is the front (+Z, red) face - the camera looks straight at it.
        expect(pixel_is(cube_pixels, kSize, kSize / 2, kSize / 2, kRed),
               "cube: the centre pixel is the front face (red)");
        expect(count_pixels(cube_pixels, kRed) > 1000, "cube: the front face covers the centre");
        // A corner is outside the cube silhouette (black clear), whatever the other faces are.
        expect(pixel_is(cube_pixels, kSize, 2, 2, kBlack), "cube: a corner is the clear colour");
        // Back-face culling with the CCW front: from straight on, only the front face is visible,
        // so no other face colour may appear at all - an inside-out cube would show the inside of
        // the far faces instead.
        expect(count_pixels(cube_pixels, kGreen) == 0 && count_pixels(cube_pixels, kBlue) == 0 &&
                   count_pixels(cube_pixels, kYellow) == 0 &&
                   count_pixels(cube_pixels, kCyan) == 0 &&
                   count_pixels(cube_pixels, kMagenta) == 0,
               "cube: only the front face is drawn (back-face culling, correct winding)");
        compare_or_update("cube", cube_pixels, kSize, update_goldens);

        // --- Depth order independence: far-then-near == near-then-far ----------------------------
        const auto far_first = scenes::make_intersecting_quads(false);
        const auto near_first = scenes::make_intersecting_quads(true);
        const std::vector<std::uint8_t> order_a =
            scenes::render_scenes(*device, {&far_first[0], &far_first[1]}, 1, kSize);
        const std::vector<std::uint8_t> order_b =
            scenes::render_scenes(*device, {&near_first[0], &near_first[1]}, 1, kSize);
        expect(order_a == order_b, "quads: far-then-near and near-then-far agree pixel for pixel");
        expect(pixel_is(order_a, kSize, kSize / 2, kSize / 2, kRed),
               "quads: the centre is the near (red) quad");
        expect(count_pixels(order_a, kBlue) > 100, "quads: the far (blue) frame is visible");
        compare_or_update("depth_order", order_a, kSize, update_goldens);

        // --- MSAA: the 4x image differs from 1x only on edge pixels
        // --------------------------------
        const scenes::Scene rotated = scenes::make_rotated_cube();
        const std::vector<std::uint8_t> msaa1 =
            scenes::render_scenes(*device, {&rotated}, 1, kSize);
        const std::vector<std::uint8_t> msaa4 =
            scenes::render_scenes(*device, {&rotated}, 4, kSize);
        expect(msaa1.size() == msaa4.size(), "msaa: both renders have the scene extent");
        std::size_t differing = 0;
        for (std::uint32_t y = 0; y < kSize; ++y) {
            for (std::uint32_t x = 0; x < kSize; ++x) {
                const std::size_t offset = (static_cast<std::size_t>(y) * kSize + x) * 4U;
                bool differs = false;
                for (std::size_t channel = 0; channel < 4; ++channel) {
                    if (msaa1[offset + channel] != msaa4[offset + channel]) {
                        differs = true;
                    }
                }
                if (differs) {
                    ++differing;
                }
            }
        }
        expect(differing > 0, "msaa: the 4x image differs somewhere (edge resolve happened)");
        // Every differing pixel must sit on the silhouette or a face edge: a differing pixel
        // whose 3x3 neighbourhood is one flat colour in BOTH images is an interior change, which
        // MSAA must never produce. (A fixed inset cannot express this - face edges run through
        // the middle of the frame.)
        std::size_t flat_differing = 0;
        const auto flat_at = [&](const std::vector<std::uint8_t>& image, std::uint32_t x,
                                 std::uint32_t y) {
            const std::size_t centre = (static_cast<std::size_t>(y) * kSize + x) * 4U;
            for (std::int32_t dy = -1; dy <= 1; ++dy) {
                for (std::int32_t dx = -1; dx <= 1; ++dx) {
                    const std::size_t at =
                        (static_cast<std::size_t>(static_cast<std::int32_t>(y) + dy) * kSize +
                         static_cast<std::size_t>(static_cast<std::int32_t>(x) + dx)) *
                        4U;
                    for (std::size_t channel = 0; channel < 4; ++channel) {
                        if (image[at + channel] != image[centre + channel]) {
                            return false;
                        }
                    }
                }
            }
            return true;
        };
        for (std::uint32_t y = 1; y + 1 < kSize; ++y) {
            for (std::uint32_t x = 1; x + 1 < kSize; ++x) {
                const std::size_t offset = (static_cast<std::size_t>(y) * kSize + x) * 4U;
                bool differs = false;
                for (std::size_t channel = 0; channel < 4; ++channel) {
                    if (msaa1[offset + channel] != msaa4[offset + channel]) {
                        differs = true;
                    }
                }
                if (differs && flat_at(msaa1, x, y) && flat_at(msaa4, x, y)) {
                    ++flat_differing;
                }
            }
        }
        expect(flat_differing == 0,
               "msaa: no flat-interior pixel differs (differences are edge-only)");
        compare_or_update("cube_msaa4", msaa4, kSize, update_goldens);
    } catch (const std::exception& error) {
        tessera::testing::err() << "draw3d_golden: unexpected exception: " << error.what() << "\n";
        return 3;
    }
    expect(tessera::rendering::vulkan::validation_message_count() == 0,
           "the run produced no validation messages");
    if (failures != 0) {
        tessera::testing::err() << "draw3d_golden: failed\n";
        return 1;
    }
    tessera::testing::out() << "draw3d_golden: ok\n";
    return 0;
}
