# SPDX-License-Identifier: MIT

# fxc compiles HLSL to DXBC, the shader format of Direct3D 11. It ships with the Windows SDK, so a
# Windows build has it; override with -DTESSERA_D3D11_FXC=. Including this module only looks for it.

if (WIN32 AND NOT TESSERA_D3D11_FXC)
    set(tessera_pf86 "$ENV{ProgramFiles\(x86\)}")
    file(GLOB tessera_fxc_candidates "${tessera_pf86}/Windows Kits/10/bin/*/x64/fxc.exe")
    list(SORT tessera_fxc_candidates COMPARE NATURAL ORDER DESCENDING)
    if (tessera_fxc_candidates)
        list(GET tessera_fxc_candidates 0 tessera_fxc_first)
        set(TESSERA_D3D11_FXC "${tessera_fxc_first}" CACHE FILEPATH "fxc.exe used to build DXBC" FORCE)
    endif()
endif()

set(TESSERA_EMBED_BYTES_SCRIPT
    ${CMAKE_CURRENT_LIST_DIR}/../src/rendering/backend/d3d11/cmake/embed_bytes.cmake)
