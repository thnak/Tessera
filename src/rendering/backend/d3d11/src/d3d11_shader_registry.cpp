// SPDX-License-Identifier: MIT

#include "d3d11_shader_registry.hpp"

#if defined(TESSERA_D3D11_HAS_DXBC)
namespace {
#include "batched2d_frag_dxbc.inc"
#include "batched2d_lcd_frag_dxbc.inc"
#include "batched2d_lcd_vert_dxbc.inc"
#include "batched2d_vert_dxbc.inc"
#include "blit_frag_dxbc.inc"
#include "blit_vert_dxbc.inc"
#include "glass_blur_frag_dxbc.inc"
#include "glass_blur_vert_dxbc.inc"
#include "storage_probe_frag_dxbc.inc"
#include "storage_probe_vert_dxbc.inc"
} // namespace
#endif

namespace tessera::rendering::d3d11 {
namespace {

#if defined(TESSERA_D3D11_HAS_DXBC)
struct Entry {
    std::string_view id;
    DxbcProgram program;
};

const Entry kTable[] = {
    {"batched2d",
     {kBatched2dVert, sizeof(kBatched2dVert), kBatched2dFrag, sizeof(kBatched2dFrag), true, true}},
    // The backend's own scaled copy (shaders/blit.hlsl); named so a pipeline can ask for it.
    {"tessera_d3d11_blit",
     {kBlitVert, sizeof(kBlitVert), kBlitFrag, sizeof(kBlitFrag), true, false}},
    {"batched2d_lcd",
     {kBatched2dLcdVert, sizeof(kBatched2dLcdVert), kBatched2dLcdFrag, sizeof(kBatched2dLcdFrag),
      true, true}},
    {"glass_blur",
     {kGlassBlurVert, sizeof(kGlassBlurVert), kGlassBlurFrag, sizeof(kGlassBlurFrag), true, false}},
    {"storage_probe",
     {kStorageProbeVert, sizeof(kStorageProbeVert), kStorageProbeFrag, sizeof(kStorageProbeFrag),
      false, true}},
};
#endif

} // namespace

const DxbcProgram* find_dxbc_program(std::string_view shader_id) {
#if defined(TESSERA_D3D11_HAS_DXBC)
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

std::vector<std::string_view> dxbc_shader_ids() {
    std::vector<std::string_view> ids;
#if defined(TESSERA_D3D11_HAS_DXBC)
    for (const Entry& entry : kTable) {
        ids.push_back(entry.id);
    }
#endif
    return ids;
}

} // namespace tessera::rendering::d3d11
