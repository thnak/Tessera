// SPDX-License-Identifier: MIT
//
// Lavapipe golden for a custom element whose pipeline shader is an add-on shader (issue #1137,
// docs/specs/custom-elements-v1.md section 3, docs/specs/shader-manifest-v1.md section 7).
//
// The fixture add-on (`tests/fixtures/add_ons/shader/`) contributes `ui/elements.json` naming
// `acme.uvgradient` and a shader manifest for it. The real codegen CLI turns those into
// `elements.g.cpp`, and the compiler resolves the element's reference into
// `ElementManifest::shader_pipeline` (shader id + SPIR-V words + packed vertex layout). The element
// source (`UVQuad.cpp`) builds its pipeline with `tessera::element::pipeline_desc`, and this test
// drives the same `ElementSceneHost::render_tick` path the production frame loop uses, reads the
// offscreen target back and pins it bit-for-bit against `tests/golden/gpu/custom_element_shader/`.
//
// Skips on a hardware device; regenerate only on a software one:
//
//   custom_element_shader_golden_tests --update-goldens

#include "elements.g.hpp"
#include "tessera/element/frame_info.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/harness/image_compare.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_CUSTOM_ELEMENT_SHADER_GOLDEN_DIR
#error                                                                                             \
    "TESSERA_CUSTOM_ELEMENT_SHADER_GOLDEN_DIR must point at tests/golden/gpu/custom_element_shader"
#endif

namespace {

namespace element = tessera::element;
namespace harness = tessera::harness;
namespace rhi = tessera::rendering::rhi;

constexpr std::uint32_t kSize = 64;

int failures = 0;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "custom_element_shader_golden: " << message << "\n";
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

void compare_or_update(const std::vector<std::uint8_t>& pixels, bool update_goldens) {
    harness::RgbaImage frame;
    frame.width = kSize;
    frame.height = kSize;
    frame.rgba = pixels;
    const std::string dir = TESSERA_CUSTOM_ELEMENT_SHADER_GOLDEN_DIR;
    const std::string file = dir + "/uvquad.png";
    if (update_goldens) {
        const auto png = harness::encode_png(frame);
        std::filesystem::create_directories(dir);
        if (expect(png.has_value(), "the frame encodes as PNG") &&
            expect(write_file(file, *png), "the golden was written")) {
            tessera::testing::out() << "custom_element_shader_golden: wrote " << file << "\n";
        }
        return;
    }
    const std::vector<std::uint8_t> bytes = read_file(file);
    if (!expect(!bytes.empty(), "the committed golden exists (" + file +
                                    "); regenerate with --update-goldens on a software device")) {
        return;
    }
    const auto baseline = harness::decode_png(bytes);
    if (!expect(baseline.has_value() && baseline->width == kSize && baseline->height == kSize,
                "the golden decodes and has the target extent")) {
        return;
    }
    const auto result = harness::compare_images(harness::CompareMode::Golden, frame, &*baseline,
                                                harness::ComparePolicy{0, 0.0});
    if (!expect(result.passed(), "bit-identical to the golden")) {
        tessera::testing::err() << "custom_element_shader_golden: mismatched="
                                << result.diff.mismatched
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
        tessera::testing::err() << "custom_element_shader_golden: unknown argument " << argv[index]
                                << "\n";
        return 2;
    }

    std::unique_ptr<rhi::Device> device;
    try {
        rhi::DeviceDesc device_desc;
        device_desc.backend = rhi::Backend::Vulkan;
        device_desc.validation = true;
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "custom_element_shader_golden: skipped (no Vulkan device: "
                                << error.what() << ")\n";
        return 0;
    }
    const auto info = tessera::rendering::vulkan::device_info(*device);
    if (!info || !info->software()) {
        tessera::testing::out() << "custom_element_shader_golden: skipped (no software Vulkan "
                                   "device)\n";
        return 0;
    }
    tessera::testing::out() << "custom_element_shader_golden: device " << info->describe() << "\n";

    // The generated registry is the compiler's output: it resolved the element's
    // `pipeline.shader` (`acme.uvgradient`) into the add-on header's id and SPIR-V arrays.
    std::vector<element::ElementManifest> manifests =
        custom_element_shader::gen::elements::manifests();
    const auto found = std::find_if(
        manifests.begin(), manifests.end(),
        [](const element::ElementManifest& manifest) { return manifest.id == "acme.UVQuad"; });
    if (!expect(found != manifests.end(), "the fixture element is in the registry")) {
        return 1;
    }
    const element::ElementManifest& manifest = *found;
    const element::ElementShaderPipeline& shader = manifest.shader_pipeline;
    expect(shader.shader_id == "acme.uvgradient", "the pipeline names the add-on shader id");
    expect(shader.vertex_spirv != nullptr && shader.vertex_spirv_bytes != 0 &&
               shader.fragment_spirv != nullptr && shader.fragment_spirv_bytes != 0,
           "the pipeline carries the add-on's vertex and fragment SPIR-V");
    expect(shader.vertex_stride == 16 && shader.vertex_attributes.size() == 2 &&
               shader.vertex_attributes[0].location == 0 &&
               shader.vertex_attributes[0].offset == 0 &&
               shader.vertex_attributes[1].location == 1 && shader.vertex_attributes[1].offset == 8,
           "the shader manifest's vertex layout is packed into the pipeline layout");

    element::ElementRegistry registry;
    expect(custom_element_shader::gen::elements::register_factories(registry) == 1,
           "the generated factory registers the element");
    element::ElementSceneHost bridge;
    bridge.set_render_device(device.get());

    tessera::ui::Node node(1);
    node.set_bounds({0.0F, 0.0F, static_cast<float>(kSize), static_cast<float>(kSize)});
    element::PropertyBag props;
    const element::FrameInfo frame{0.0, 0, 60.0F, 1.0F};
    if (!expect(bridge.register_element(node, registry, manifest, props, frame).has_value(),
                "the element attaches and creates its resolved pipeline")) {
        return 1;
    }
    bridge.render_tick(*device);
    if (!expect(bridge.has_composite(node), "the offscreen render produced a composite")) {
        return 1;
    }
    const rhi::Extent2D extent = bridge.rendered_extent(node);
    const std::span<const std::uint8_t> pixels = bridge.rendered_pixels(node);
    if (!expect(extent.width == kSize && extent.height == kSize &&
                    pixels.size() == static_cast<std::size_t>(kSize) * kSize * 4U,
                "the readback is one RGBA8 target at the element extent")) {
        return 1;
    }
    // A UV gradient (red = u, green = v): every pixel is opaque and the red channel rises left to
    // right (invariant under a vertical flip, so the check does not depend on the readback
    // orientation the golden pins).
    bool opaque = true;
    for (std::size_t at = 3; at < pixels.size(); at += 4) {
        opaque = opaque && pixels[at] == 255;
    }
    expect(opaque, "every fragment is opaque");
    const std::size_t left = static_cast<std::size_t>(kSize / 2) * kSize * 4U + 2U * 4U;
    const std::size_t right = static_cast<std::size_t>(kSize / 2) * kSize * 4U + (kSize - 3U) * 4U;
    expect(pixels[right] > pixels[left], "the red channel rises with u");

    compare_or_update(std::vector<std::uint8_t>(pixels.begin(), pixels.end()), update_goldens);

    if (failures != 0) {
        tessera::testing::err() << "custom_element_shader_golden: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "custom_element_shader_golden: ok\n";
    return 0;
}
