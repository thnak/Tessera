// SPDX-License-Identifier: MIT

#include "viewer3d_loader_fixtures.hpp"

#include <cstdint>
#include <cstdio>
#include <vector>

namespace viewer3d_loader_test {
using namespace tessera::ui::viewer3d;

// --- valid fixtures -------------------------------------------------------

void valid_glb_triangle() {
    auto loaded = load_model_from_bytes(valid_glb());
    expect(loaded.has_value(), "valid GLB loads");
    if (!loaded) {
        return;
    }
    const Model& model = loaded->model;
    expect(model.draws.size() == 1 && model.vertices.size() == 3 && model.indices.size() == 3,
           "one draw, 3 verts/indices");
    expect(model.materials.size() == 1 && model.images.empty(), "one material, no images");
    if (model.draws.size() != 1 || model.vertices.size() != 3 || model.materials.empty()) {
        return;
    }
    const DrawItem& draw = model.draws[0];
    expect(draw.vertex_offset == 0 && draw.vertex_count == 3 && draw.index_offset == 0 &&
               draw.index_count == 3,
           "ranges");
    expect(draw.material == 0, "material index");
    expect(near_vec(model.bounds_min, Vec3{0, 0, 0}), "bounds min");
    expect(near_vec(model.bounds_max, Vec3{1, 1, 0}), "bounds max");
    expect(draw.world.m == Mat4::identity().m, "identity world");
    expect_near(model.vertices[1].position[0], 1.0F, "vertex 1 x");
    expect_near(model.vertices[2].position[1], 1.0F, "vertex 2 y");
    expect_near(model.vertices[0].normal[2], 1.0F, "normal z");
    expect_near(model.vertices[1].uv[0], 1.0F, "uv u");
    expect(model.materials[0].base_color_factor[0] == 1.0F &&
               model.materials[0].base_color_factor[1] == 0.0F,
           "red/green factors");
    expect(!model.materials[0].unlit, "lit by default");
    expect(model.scene_index == 0, "scene 0");
}

// .gltf JSON with one embedded base64 buffer (positions+normals+uvs+indices concatenated).
void valid_gltf_embedded() {
    const char* json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":3,"material":0}]}],"materials":[{}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":2,"componentType":5126,"count":3,"type":"VEC2"},{"bufferView":3,"componentType":5123,"count":3,"type":"SCALAR"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36},{"buffer":0,"byteOffset":72,"byteLength":24},{"buffer":0,"byteOffset":96,"byteLength":6}],"buffers":[{"byteLength":104,"uri":"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAABAAIAAAA="}]})";
    auto loaded = load_model_from_bytes(as_bytes(json));
    expect(loaded.has_value(), "embedded glTF buffer loads");
    if (!loaded) {
        return;
    }
    expect(loaded->model.draws.size() == 1 && loaded->model.vertices.size() == 3,
           "embedded: one draw, 3 verts");
    expect_near(loaded->model.bounds_max.x, 1.0F, "embedded bounds max x");
}

void node_hierarchy_flatten() {
    // Root translates +X by 2, child mesh node: world positions shift by 2.
    const char* json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"children":[1],"translation":[2,0,0]},{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":3}]}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":2,"componentType":5126,"count":3,"type":"VEC2"},{"bufferView":3,"componentType":5123,"count":3,"type":"SCALAR"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36},{"buffer":0,"byteOffset":72,"byteLength":24},{"buffer":0,"byteOffset":96,"byteLength":6}],"buffers":[{"byteLength":104}]})";
    auto loaded = load_model_from_bytes(make_glb(json, triangle_bin()));
    expect(loaded.has_value(), "hierarchy loads");
    if (!loaded) {
        return;
    }
    expect(near_vec(loaded->model.bounds_min, Vec3{2, 0, 0}), "hierarchy bounds min");
    expect(near_vec(loaded->model.bounds_max, Vec3{3, 1, 0}), "hierarchy bounds max");
    expect(!loaded->model.draws.empty() && loaded->model.draws[0].material == 0,
           "default material");
    expect_diag(*loaded, DiagnosticCode::NoMaterialDefaulted, "no-material",
                "default material diagnostic");
}

void non_indexed_primitive() {
    const char* json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"material":0}]}],"materials":[{}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":2,"componentType":5126,"count":3,"type":"VEC2"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36},{"buffer":0,"byteOffset":72,"byteLength":24}],"buffers":[{"byteLength":96}]})";
    auto loaded = load_model_from_bytes(make_glb(json, triangle_bin()));
    expect(loaded.has_value(), "non-indexed loads");
    if (!loaded) {
        return;
    }
    expect(loaded->model.indices.size() == 3 && loaded->model.indices[2] == 2,
           "synthesized indices");
}
// --- corrupt cases (section 6) -------------------------------------------

void expect_load_error(const std::vector<std::uint8_t>& bytes, LoadLimits limits,
                       const char* what) {
    expect(!load_model_from_bytes(bytes, limits).has_value(), what);
}
void expect_glb_error(const char* json, const char* what) {
    expect_load_error(make_glb(json, triangle_bin()), {}, what);
}
void corrupt_cases() {
    const std::vector<std::uint8_t> good = valid_glb();
    { // truncated GLB, bad magic (falls back to JSON parse), bad version (3): all rejected
        std::vector<std::uint8_t> cut = good;
        cut.resize(good.size() / 2);
        expect_load_error(cut, {}, "truncated GLB rejected");
        std::vector<std::uint8_t> bad_magic = good;
        bad_magic[0] = 'X';
        expect_load_error(bad_magic, {}, "bad magic rejected");
        std::vector<std::uint8_t> bad_version = good;
        bad_version[4] = 3;
        expect_load_error(bad_version, {}, "bad version rejected");
    }
    expect_load_error(as_bytes("this is not json at all {{{"), {}, "invalid JSON rejected");
    expect_load_error({}, {}, "empty input rejected");
    { // buffer overrun: bufferView past the 104-byte buffer
        const char* json =
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"material":0}]}],"materials":[{}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"}],"bufferViews":[{"buffer":0,"byteOffset":90,"byteLength":36}],"buffers":[{"byteLength":104}]})";
        expect_glb_error(json, "bufferView overrun rejected");
    }
    { // accessor overrun: count extends past the bufferView
        const char* json =
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"material":0}]}],"materials":[{}],"accessors":[{"bufferView":0,"componentType":5126,"count":99,"type":"VEC3"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36}],"buffers":[{"byteLength":104}]})";
        expect_glb_error(json, "accessor overrun rejected");
    }
    { // index past vertex count (index bytes 0,1,7 with only 3 vertices)
        std::vector<std::uint8_t> bin = triangle_bin();
        bin[96] = 0;
        bin[98] = 1;
        bin[100] = 7;
        expect_load_error(make_glb(kTriangleJson, bin), {}, "index out of range rejected");
    }
    { // node cycle: node 0 child 1, node 1 child 0. cgltf fixup rejects a second parent.
        const char* json =
            R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"children":[1]},{"children":[0]}]})";
        expect_load_error(make_glb(json, {}), {}, "node cycle rejected");
    }
    { // required Draco + unknown required extension both fail as UnsupportedExtension
        const char* draco =
            R"({"asset":{"version":"2.0"},"extensionsUsed":["KHR_draco_mesh_compression"],"extensionsRequired":["KHR_draco_mesh_compression"]})";
        auto draco_loaded = load_model_from_bytes(as_bytes(draco));
        expect(!draco_loaded.has_value() &&
                   draco_loaded.error().code == LoadErrorCode::UnsupportedExtension &&
                   draco_loaded.error().detail == "KHR_draco_mesh_compression",
               "required Draco rejected");
        const char* unknown =
            R"({"asset":{"version":"2.0"},"extensionsUsed":["EXT_totally_unknown"],"extensionsRequired":["EXT_totally_unknown"]})";
        auto unknown_loaded = load_model_from_bytes(as_bytes(unknown));
        expect(!unknown_loaded.has_value() &&
                   unknown_loaded.error().code == LoadErrorCode::UnsupportedExtension,
               "unknown required extension rejected");
    }
    { // sparse accessor rejected (V1)
        const char* json =
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"material":0}]}],"materials":[{}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","sparse":{"count":1,"indices":{"bufferView":0,"componentType":5123},"values":{"bufferView":0}}}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":104}],"buffers":[{"byteLength":104}]})";
        expect_glb_error(json, "sparse accessor rejected");
    }
    { // external buffer URI (no bytes in this loader)
        const char* json =
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"material":0}]}],"materials":[{}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36}],"buffers":[{"byteLength":36,"uri":"geometry.bin"}]})";
        auto loaded = load_model_from_bytes(as_bytes(json));
        expect(!loaded.has_value() && loaded.error().code == LoadErrorCode::MissingBuffer,
               "external buffer is MissingBuffer");
    }
    { // primitive with no POSITION
        const char* json =
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"NORMAL":1},"material":0}]}],"materials":[{}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36}],"buffers":[{"byteLength":104}]})";
        expect_glb_error(json, "missing POSITION rejected");
    }
    { // non-triangle primitive (LINES = 1)
        const char* json =
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"material":0,"mode":1}]}],"materials":[{}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36}],"buffers":[{"byteLength":104}]})";
        expect_glb_error(json, "line primitive rejected");
    }
}

// --- fuzz-lite ------------------------------------------------------------

std::uint32_t lcg(std::uint32_t& state) noexcept {
    state = state * 1664525U + 1013904223U;
    return state;
}

void fuzz_lite() {
    const std::vector<std::uint8_t> good = valid_glb();
    std::uint32_t state = 0x1722U;
    int accepted = 0;
    for (int iteration = 0; iteration < 512; ++iteration) {
        std::vector<std::uint8_t> mutant = good;
        const unsigned flips = 1U + (lcg(state) % 4U);
        for (unsigned f = 0; f < flips; ++f) {
            const std::size_t pos = static_cast<std::size_t>(lcg(state) % mutant.size());
            mutant[pos] = static_cast<std::uint8_t>(lcg(state) & 0xFFU);
        }
        if (iteration % 17 == 0 && mutant.size() > 8) {
            mutant.resize(static_cast<std::size_t>(lcg(state) % mutant.size()));
        }
        // Must return (error or model), never crash; padding-only mutations may still load.
        if (load_model_from_bytes(mutant).has_value()) {
            ++accepted;
        }
    }
    // Deterministic mutator; the bound guards against a loader that accepts everything.
    expect(accepted < 512, "fuzz-lite: mutations are rejected");
    std::fprintf(stderr, "fuzz-lite mutations accepted: %d/512\n", accepted);
}

} // namespace viewer3d_loader_test

int main() {
    using namespace viewer3d_loader_test;
    valid_glb_triangle();
    valid_gltf_embedded();
    node_hierarchy_flatten();
    non_indexed_primitive();
    corrupt_cases();
    viewer3d_extension_cases();
    viewer3d_limit_cases();
    fuzz_lite();
    if (viewer3d_loader_test::g_failures != 0) {
        std::fprintf(stderr, "%d expectation(s) failed\n", viewer3d_loader_test::g_failures);
        return 1;
    }
    std::fprintf(stderr, "viewer3d_loader: all expectations passed\n");
    return 0;
}
