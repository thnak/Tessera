// SPDX-License-Identifier: MIT

#include "viewer3d_loader_fixtures.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace viewer3d_loader_test {
using namespace tessera::ui::viewer3d;

// --- extension pins -------------------------------------------------------

void viewer3d_extension_cases() {
    { // unlit + emissive strength fold
        const char* json =
            R"({"asset":{"version":"2.0"},"extensionsUsed":["KHR_materials_unlit","KHR_materials_emissive_strength"],"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],"materials":[{"emissiveFactor":[0.5,0.25,0],"extensions":{"KHR_materials_unlit":{},"KHR_materials_emissive_strength":{"emissiveStrength":2.5}},"pbrMetallicRoughness":{"baseColorFactor":[0.2,0.4,0.6,1]}}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],"buffers":[{"byteLength":104}]})";
        auto loaded = load_model_from_bytes(make_glb(json, triangle_bin()));
        expect(loaded.has_value(), "unlit fixture loads");
        if (loaded && !loaded->model.materials.empty()) {
            const Material& m = loaded->model.materials[0];
            expect(m.unlit, "unlit flag folded");
            expect_near(m.emissive_strength, 2.5F, "emissive strength folded");
            expect_near(m.emissive_factor[0], 0.5F, "emissive factor");
            expect_near(m.base_color_factor[2], 0.6F, "base blue");
        }
    }
    { // ior ignored + diagnostic, punctual lights ignored + diagnostic
        const char* json =
            R"({"asset":{"version":"2.0"},"extensionsUsed":["KHR_materials_ior","KHR_lights_punctual"],"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0,"extensions":{"KHR_lights_punctual":{"light":0}}}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],"materials":[{"extensions":{"KHR_materials_ior":{"ior":1.5}}}],"extensions":{"KHR_lights_punctual":{"lights":[{"type":"directional","color":[1,1,1]}]}},"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],"buffers":[{"byteLength":104}]})";
        auto loaded = load_model_from_bytes(make_glb(json, triangle_bin()));
        expect(loaded.has_value(), "ior/lights fixture loads (bind pose)");
        if (loaded) {
            expect_diag(*loaded, DiagnosticCode::UnsupportedExtensionIgnored, "KHR_materials_ior",
                        "ior diagnostic");
            expect_diag(*loaded, DiagnosticCode::PunctualLightsIgnored, "lights",
                        "punctual diagnostic");
        }
    }
    { // texture transform fold (texcoord 0) + image decode from bufferView
        // GLB: triangle bin (104 B) + 1x1 red PNG (70 B) appended at offset 104 (pad to 176).
        // The image bufferView addresses bytes inside the single GLB buffer.
        const std::uint8_t png[] = {
            0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48,
            0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00,
            0x00, 0x1F, 0x15, 0xC4, 0x89, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x44, 0x41, 0x54, 0x78,
            0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0xF0, 0x1F, 0x00, 0x05, 0x00, 0x01, 0xFF, 0x89, 0x99,
            0x3D, 0x1D, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82};
        std::vector<std::uint8_t> bin = triangle_bin();
        bin.insert(bin.end(), png, png + sizeof(png));
        while (bin.size() % 4U != 0U) {
            bin.push_back(0);
        }
        const char* json =
            R"({"asset":{"version":"2.0"},"extensionsUsed":["KHR_texture_transform"],"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":3,"material":0}]}],"materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0,"extensions":{"KHR_texture_transform":{"offset":[0.25,0.5],"rotation":0.5,"scale":[2,3]}}}}}],"textures":[{"source":0}],"images":[{"bufferView":4,"mimeType":"image/png"}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":2,"componentType":5126,"count":3,"type":"VEC2"},{"bufferView":3,"componentType":5123,"count":3,"type":"SCALAR"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36},{"buffer":0,"byteOffset":72,"byteLength":24},{"buffer":0,"byteOffset":96,"byteLength":6},{"buffer":0,"byteOffset":104,"byteLength":70}],"buffers":[{"byteLength":176}]})";
        auto loaded = load_model_from_bytes(make_glb(json, bin));
        expect(loaded.has_value(), "texture transform fixture loads");
        if (loaded && !loaded->model.materials.empty()) {
            const Material& m = loaded->model.materials[0];
            expect(m.base_color.image == 0, "base color image index");
            expect_near(m.base_color.transform.offset[0], 0.25F, "uv offset x");
            expect_near(m.base_color.transform.scale[1], 3.0F, "uv scale y");
            expect_near(m.base_color.transform.rotation, 0.5F, "uv rotation");
            expect(loaded->model.images.size() == 1, "one decoded image");
            if (loaded->model.images.size() == 1) {
                const DecodedModelImage& image = loaded->model.images[0];
                expect(image.width == 1 && image.height == 1 && image.rgba.size() == 4,
                       "decoded 1x1 RGBA");
                expect(image.rgba.empty() || image.rgba[0] == 0xFF, "red channel");
            }
        }
    }
    { // quantized positions (uint16 normalized) decode to floats; offsets 0/18/54, padded 60.
        std::vector<std::uint8_t> bin;
        const std::uint16_t qpos[] = {0, 0, 0, 65535, 0, 0, 0, 65535, 0};
        for (std::uint16_t v : qpos) {
            append_u16(bin, v);
        }
        const float nrm[] = {0, 0, 1, 0, 0, 1, 0, 0, 1};
        append_f32s(bin, nrm, 9);
        append_u16(bin, 0);
        append_u16(bin, 1);
        append_u16(bin, 2);
        while (bin.size() % 4U != 0U) {
            bin.push_back(0);
        }
        // offsets: pos 0..17, normals 18..53, indices 54..59, padded 60. Accessor offsets zero.
        const char* json =
            R"({"asset":{"version":"2.0"},"extensionsUsed":["KHR_mesh_quantization"],"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1},"indices":2,"material":0}]}],"materials":[{}],"accessors":[{"bufferView":0,"componentType":5123,"count":3,"normalized":true,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":2,"componentType":5123,"count":3,"type":"SCALAR"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":18},{"buffer":0,"byteOffset":18,"byteLength":36},{"buffer":0,"byteOffset":54,"byteLength":6}],"buffers":[{"byteLength":60}]})";
        auto loaded = load_model_from_bytes(make_glb(json, bin));
        expect(loaded.has_value(), "quantized fixture loads");
        if (loaded && loaded->model.vertices.size() == 3) {
            expect_near(loaded->model.vertices[1].position[0], 1.0F, "quantized x=1");
            expect_near(loaded->model.vertices[2].position[1], 1.0F, "quantized y=1");
            expect_near(loaded->model.bounds_max.x, 1.0F, "quantized bounds");
        }
    }
    { // vertex color fold: COLOR_0 ubyte vec4 (255,128,0,255) x3 multiplies base (1,1,1,1)
        std::vector<std::uint8_t> bin = triangle_bin();
        // append color bytes at 104..115 (12 bytes), buffer grows; fixture uses second buffer.
        const std::uint8_t colors[] = {255, 128, 0, 255, 255, 128, 0, 255, 255, 128, 0, 255};
        bin.insert(bin.end(), colors, colors + 12);
        const char* json =
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2,"COLOR_0":4},"indices":3,"material":0}]}],"materials":[{}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":2,"componentType":5126,"count":3,"type":"VEC2"},{"bufferView":3,"componentType":5123,"count":3,"type":"SCALAR"},{"bufferView":4,"componentType":5121,"count":3,"normalized":true,"type":"VEC4"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36},{"buffer":0,"byteOffset":72,"byteLength":24},{"buffer":0,"byteOffset":96,"byteLength":6},{"buffer":0,"byteOffset":104,"byteLength":12}],"buffers":[{"byteLength":116}]})";
        auto loaded = load_model_from_bytes(make_glb(json, bin));
        expect(loaded.has_value(), "vertex color fixture loads");
        if (loaded && !loaded->model.materials.empty()) {
            expect_near(loaded->model.materials[0].base_color_factor[0], 1.0F, "vc red");
            expect_near(loaded->model.materials[0].base_color_factor[1], 128.0F / 255.0F,
                        "vc green");
            expect_near(loaded->model.materials[0].base_color_factor[2], 0.0F, "vc blue");
            expect_diag(*loaded, DiagnosticCode::VertexColorApplied, "vertex-color",
                        "vertex color diagnostic");
        }
    }
    { // multiple scenes: default only + diagnostic
        const char* json =
            R"({"asset":{"version":"2.0"},"scene":1,"scenes":[{"nodes":[0]},{"nodes":[0],"name":"second"}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],"buffers":[{"byteLength":104}]})";
        auto loaded = load_model_from_bytes(make_glb(json, triangle_bin()));
        expect(loaded.has_value(), "multi-scene loads");
        if (loaded) {
            expect(loaded->model.scene_index == 1, "default scene index");
            expect_diag(*loaded, DiagnosticCode::MultipleScenesIgnored, "multiple-scenes",
                        "multiple scenes diagnostic");
        }
    }
}

// --- section 9 limits -----------------------------------------------------

void viewer3d_limit_cases() {
    { // file-size cap: tightened to just below the valid GLB size
        const std::vector<std::uint8_t> good = valid_glb();
        LoadLimits limits;
        limits.max_file_bytes = good.size() - 1;
        expect_limit_error(load_model_from_bytes(good, limits), "file-size", "file-size cap");
        LoadLimits exact;
        exact.max_file_bytes = good.size();
        expect(load_model_from_bytes(good, exact).has_value(), "file-size exact boundary passes");
    }
    { // node cap: 2-node hierarchy fails at cap 1, passes at cap 2 (boundary).
        const char* json =
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"children":[1]},{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],"buffers":[{"byteLength":104}]})";
        const std::vector<std::uint8_t> bytes = make_glb(json, triangle_bin());
        LoadLimits cap1;
        cap1.max_nodes = 1;
        expect_limit_error(load_model_from_bytes(bytes, cap1), "nodes", "node cap exceeded");
        LoadLimits cap2;
        cap2.max_nodes = 2;
        expect(load_model_from_bytes(bytes, cap2).has_value(), "node cap exact boundary passes");
    }
    { // triangle cap: 1 triangle passes at cap 1; a 2-triangle primitive fails.
        LoadLimits one;
        one.max_triangles = 1;
        expect(load_model_from_bytes(valid_glb(), one).has_value(), "triangle cap boundary");
        const char* json =
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}],"accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3"},{"bufferView":1,"componentType":5123,"count":6,"type":"SCALAR"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":48},{"buffer":0,"byteOffset":48,"byteLength":12}],"buffers":[{"byteLength":104}]})";
        expect_limit_error(load_model_from_bytes(make_glb(json, triangle_bin()), one), "triangles",
                           "triangle cap exceeded");
    }
    { // node depth cap: chain of 3 fails at cap 2, passes at cap 3
        const char* json =
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"children":[1]},{"children":[2]},{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],"buffers":[{"byteLength":104}]})";
        const std::vector<std::uint8_t> bytes = make_glb(json, triangle_bin());
        LoadLimits cap2;
        cap2.max_node_depth = 2;
        expect_limit_error(load_model_from_bytes(bytes, cap2), "node-depth",
                           "node depth cap exceeded");
        LoadLimits cap3;
        cap3.max_node_depth = 3;
        expect(load_model_from_bytes(bytes, cap3).has_value(), "node depth boundary passes");
    }
    { // clamp: over-cap values clamp to hard caps; zero means default
        const LoadLimits clamped = clamp_load_limits(
            LoadLimits{.max_file_bytes = 0, .max_nodes = 999999, .max_triangles = 0});
        expect(clamped.max_nodes == 100000 && clamped.max_node_depth == 64, "hard caps");
        expect(clamped.max_file_bytes == 32U * 1024U * 1024U && clamped.max_triangles == 1000000,
               "zero means default");
    }
    { // parse budget: tiny cap fails with OutOfMemory, never a crash
        LoadLimits tiny;
        tiny.max_parse_bytes = 16; // file cap stays generous; parse cap is the gate
        auto loaded = load_model_from_bytes(valid_glb(), tiny);
        expect(!loaded.has_value() && loaded.error().code == LoadErrorCode::OutOfMemory,
               "parse memory cap");
    }
}

} // namespace viewer3d_loader_test
