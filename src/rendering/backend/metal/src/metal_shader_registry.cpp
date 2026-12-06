// SPDX-License-Identifier: MIT

#include "tessera/rendering/gpu/shader_ids.hpp"
#include "tessera/rendering/metal/metal_shader_registry.hpp"

#include <array>
#include <cstddef>

// The MSL sources are embedded at configure time by the backend's CMakeLists.txt when
// TESSERA_SHADER_CROSS is ON (ADR-049). Without it the table is empty and a Metal pipeline that
// asks for a shader id fails loudly rather than drawing nothing - the same "no silent fallback"
// rule the rest of the RHI follows.
#if defined(TESSERA_METAL_HAS_MSL)

// Each .inc is one raw string literal, so it is bound to a named constant here rather than pasted
// at file scope.
constexpr char kBatched2dVertMsl[] =
#include "batched2d_vert_msl.inc"
    ;
constexpr char kBatched2dFragMsl[] =
#include "batched2d_frag_msl.inc"
    ;
constexpr char kBatched2dArrayVertMsl[] =
#include "batched2d_array_vert_msl.inc"
    ;
constexpr char kBatched2dArrayFragMsl[] =
#include "batched2d_array_frag_msl.inc"
    ;
constexpr char kGlassBlurVertMsl[] =
#include "glass_blur_vert_msl.inc"
    ;
constexpr char kGlassBlurFragMsl[] =
#include "glass_blur_frag_msl.inc"
    ;
constexpr char kStorageProbeVertMsl[] =
#include "storage_probe_vert_msl.inc"
    ;
constexpr char kStorageProbeFragMsl[] =
#include "storage_probe_frag_msl.inc"
    ;
constexpr char kComputeConformanceMsl[] =
#include "compute_conformance_comp_msl.inc"
    ;

#endif

namespace tessera::rendering::metal {
namespace {

struct Entry {
    std::string_view id;
    MslProgram program;
};

#ifdef TESSERA_METAL_HAS_MSL

// SPIRV-Cross emits `main0` for a GLSL `main` in both stages, so the entry names are the same for
// every program here. They are recorded per program anyway: a future shader with a different entry
// name must not silently inherit this one.
//
// The fragment slots are what SPIRV-Cross numbered in the generated MSL: batched2d declares the
// clip record buffer first (buffer(0)) and the push-constant block second (buffer(1)); glass_blur
// has only the push-constant block (buffer(0)); the probe has only its storage buffer (buffer(0)).
// metal_shader_registry_tests checks each against the MSL text, so a tool upgrade that renumbers
// them fails a test instead of binding the wrong buffer.
constexpr std::array<Entry, 5> kEntries{{
    {gpu::kBatched2dShaderId,
     MslProgram{kBatched2dVertMsl, kBatched2dFragMsl, "main0", "main0", 1, 0}},
    // The descriptor-indexing variant: the same slots as batched2d, with texture and sampler arrays
    // in place of the single pair.
    {gpu::kBatched2dArrayShaderId,
     MslProgram{kBatched2dArrayVertMsl, kBatched2dArrayFragMsl, "main0", "main0", 1, 0, 16}},
    {gpu::kGlassBlurShaderId,
     MslProgram{kGlassBlurVertMsl, kGlassBlurFragMsl, "main0", "main0", 0, kNoMslBuffer}},
    {kStorageProbeShaderId,
     MslProgram{kStorageProbeVertMsl, kStorageProbeFragMsl, "main0", "main0", 0, 0}},
    // A hand-written compute kernel: no render stages, buffers at 0 and 1, the push block at 2, and
    // a 256 x 1 x 1 threadgroup (the registry test pins the text to these).
    {kComputeConformanceShaderId, MslProgram{{},
                                             {},
                                             "main0",
                                             "main0",
                                             0,
                                             kNoMslBuffer,
                                             0,
                                             kComputeConformanceMsl,
                                             "compute_conformance_main",
                                             2,
                                             256,
                                             1,
                                             1}},
}};

#else

constexpr std::array<Entry, 0> kEntries{};

#endif

} // namespace

const MslProgram* find_msl_program(std::string_view shader_id) {
    if (shader_id.empty()) {
        return nullptr;
    }
    for (const Entry& entry : kEntries) {
        if (entry.id == shader_id) {
            return &entry.program;
        }
    }
    return nullptr;
}

std::vector<std::string_view> msl_shader_ids() {
    std::vector<std::string_view> ids;
    ids.reserve(kEntries.size());
    for (const Entry& entry : kEntries) {
        ids.push_back(entry.id);
    }
    return ids;
}

bool has_msl_shaders() {
    return !kEntries.empty();
}

} // namespace tessera::rendering::metal
