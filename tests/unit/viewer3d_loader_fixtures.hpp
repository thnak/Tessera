// SPDX-License-Identifier: MIT
//
// Loader unit tests for the 3D viewer (ADR-099 slice 1, docs/design/viewer3d.md sections 3, 6, 9):
// valid in-code fixtures, every section 6 corrupt case, section 1.1 extension pins, section 9
// limits, and a deterministic fuzz-lite mutator. Fixtures are byte arrays in code (no assets).

#pragma once

#include "tessera/ui/viewer3d/gltf_loader.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <expected>
#include <string>
#include <vector>

namespace viewer3d_loader_test {

inline int g_failures = 0;

inline void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}
inline void expect_near(float a, float b, const char* what) {
    expect(std::fabs(a - b) <= 1e-4F, what);
}

using namespace tessera::ui::viewer3d;

inline void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}
inline void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        const auto shift = static_cast<unsigned>(8 * i);
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}
inline void append_text(std::vector<std::uint8_t>& out, const std::string& text) {
    out.insert(out.end(), text.begin(), text.end());
}
inline void pad4(std::vector<std::uint8_t>& out) { // JSON chunk pads with spaces
    while (out.size() % 4U != 0U) {
        out.push_back(0x20U);
    }
}

inline void append_f32s(std::vector<std::uint8_t>& bin, const float* values, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &values[i], 4);
        append_u32(bin, bits);
    }
}
// Shared payload: positions (0,0,0)(1,0,0)(0,1,0), normals (0,0,1)x3, uvs (0,0)(1,0)(0,1),
// indices u16 0,1,2. Offsets 0/36/72/96, total 102 -> padded 104.
inline std::vector<std::uint8_t> triangle_bin() {
    std::vector<std::uint8_t> bin;
    const float positions[] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    const float normals[] = {0, 0, 1, 0, 0, 1, 0, 0, 1};
    const float uvs[] = {0, 0, 1, 0, 0, 1};
    append_f32s(bin, positions, 9);
    append_f32s(bin, normals, 9);
    append_f32s(bin, uvs, 6);
    append_u16(bin, 0);
    append_u16(bin, 1);
    append_u16(bin, 2);
    while (bin.size() % 4U != 0U) {
        bin.push_back(0);
    }
    return bin;
}

inline const char* kTriangleJson =
    R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":3,"material":0}]}],"materials":[{"pbrMetallicRoughness":{"baseColorFactor":[1,0,0,1]}}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":2,"componentType":5126,"count":3,"type":"VEC2"},{"bufferView":3,"componentType":5123,"count":3,"type":"SCALAR"}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36},{"buffer":0,"byteOffset":72,"byteLength":24},{"buffer":0,"byteOffset":96,"byteLength":6}],"buffers":[{"byteLength":104}]})";

inline std::vector<std::uint8_t> make_glb(const std::string& json,
                                          const std::vector<std::uint8_t>& bin) {
    std::vector<std::uint8_t> json_bytes(json.begin(), json.end());
    pad4(json_bytes);
    std::vector<std::uint8_t> bin_bytes = bin;
    while (bin_bytes.size() % 4U != 0U) {
        bin_bytes.push_back(0);
    }
    std::vector<std::uint8_t> out;
    append_text(out, "glTF");
    append_u32(out, 2);
    append_u32(out, static_cast<std::uint32_t>(12 + 8 + json_bytes.size() + 8 + bin_bytes.size()));
    append_u32(out, static_cast<std::uint32_t>(json_bytes.size()));
    append_text(out, "JSON");
    out.insert(out.end(), json_bytes.begin(), json_bytes.end());
    append_u32(out, static_cast<std::uint32_t>(bin_bytes.size()));
    append_text(out, std::string("BIN\0", 4));
    out.insert(out.end(), bin_bytes.begin(), bin_bytes.end());
    return out;
}

inline std::vector<std::uint8_t> valid_glb() {
    return make_glb(kTriangleJson, triangle_bin());
}

inline bool near_vec(const Vec3& a, const Vec3& b) {
    return std::fabs(a.x - b.x) <= 1e-4F && std::fabs(a.y - b.y) <= 1e-4F &&
           std::fabs(a.z - b.z) <= 1e-4F;
}

inline bool has_diag(const std::vector<Diagnostic>& diagnostics, DiagnosticCode code,
                     const char* detail) {
    for (const Diagnostic& d : diagnostics) {
        if (d.code == code && d.detail == detail) {
            return true;
        }
    }
    return false;
}
inline void expect_diag(const LoadOutcome& out, DiagnosticCode code, const char* detail,
                        const char* what) {
    expect(has_diag(out.diagnostics, code, detail), what);
}

inline std::vector<std::uint8_t> as_bytes(const std::string& text) {
    return {text.begin(), text.end()};
}

inline void expect_limit_error(const std::expected<LoadOutcome, LoadError>& loaded,
                               const char* detail, const char* what) {
    expect(!loaded.has_value() && loaded.error().code == LoadErrorCode::LimitExceeded &&
               loaded.error().detail == detail,
           what);
}

void viewer3d_extension_cases();
void viewer3d_limit_cases();

} // namespace viewer3d_loader_test
