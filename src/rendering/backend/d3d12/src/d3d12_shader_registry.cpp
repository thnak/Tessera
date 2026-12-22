// SPDX-License-Identifier: MIT

#include "d3d12_shader_registry.hpp"

#if defined(TESSERA_D3D12_HAS_DXIL)
namespace {
#include "batched2d_frag_dxil.inc"
#include "batched2d_nv12_frag_dxil.inc"
#include "batched2d_nv12_vert_dxil.inc"
#include "batched2d_vert_dxil.inc"
#include "glass_blur_frag_dxil.inc"
#include "glass_blur_vert_dxil.inc"
#include "storage_probe_frag_dxil.inc"
#include "storage_probe_vert_dxil.inc"
} // namespace
#endif

namespace tessera::rendering::d3d12 {
namespace {

#if defined(TESSERA_D3D12_HAS_DXIL)
struct Entry {
    std::string_view id;
    DxilProgram program;
};

const Entry kTable[] = {
    {"batched2d",
     {kBatched2dVert, sizeof(kBatched2dVert), kBatched2dFrag, sizeof(kBatched2dFrag), true, true}},
    {"batched2d_nv12",
     {kBatched2dNv12Vert, sizeof(kBatched2dNv12Vert), kBatched2dNv12Frag,
      sizeof(kBatched2dNv12Frag), true, true, true}},
    {"glass_blur",
     {kGlassBlurVert, sizeof(kGlassBlurVert), kGlassBlurFrag, sizeof(kGlassBlurFrag), true, false}},
    {"storage_probe",
     {kStorageProbeVert, sizeof(kStorageProbeVert), kStorageProbeFrag, sizeof(kStorageProbeFrag),
      false, true}},
};
#endif

} // namespace

const DxilProgram* find_dxil_program(std::string_view shader_id) {
#if defined(TESSERA_D3D12_HAS_DXIL)
    for (const Entry& entry : kTable) {
        if (entry.id == shader_id) {
            return &entry.program;
        }
    }
#else
    static_cast<void>(shader_id);
#endif
    return nullptr;
}

std::vector<std::string_view> dxil_shader_ids() {
    std::vector<std::string_view> ids;
#if defined(TESSERA_D3D12_HAS_DXIL)
    for (const Entry& entry : kTable) {
        ids.push_back(entry.id);
    }
#endif
    return ids;
}

} // namespace tessera::rendering::d3d12
