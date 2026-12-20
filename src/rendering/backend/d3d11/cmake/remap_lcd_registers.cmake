# SPDX-License-Identifier: MIT

# The LCD fragment program (batched2d_lcd.frag) has no portable branch, because WGSL has no output
# index: its combined image sampler lands at t0/s0 in SPIRV-Cross's HLSL, where the record buffer
# already sits. D3D11 uses the portable register map (records t0, image t1, sampler s2, push b0), so
# move the image and its sampler there.
#
# Invoked as: cmake -DHLSL=<file> -DSTAGE=<vert|frag> -P remap_lcd_registers.cmake (the vertex stage has
# no image, so it is left alone).

if (NOT DEFINED HLSL OR NOT EXISTS "${HLSL}")
    message(FATAL_ERROR "remap_lcd_registers: HLSL input is missing")
endif()
if (STAGE STREQUAL "vert")
    return()
endif()
file(READ "${HLSL}" text)
string(REPLACE "u_texture : register(t0);" "u_texture : register(t1);" text "${text}")
string(REPLACE "_u_texture_sampler : register(s0);" "_u_texture_sampler : register(s2);" text "${text}")
if (NOT text MATCHES "u_texture : register\\(t1\\)" OR
    NOT text MATCHES "_u_texture_sampler : register\\(s2\\)")
    message(FATAL_ERROR "remap_lcd_registers: the expected image and sampler declarations are gone")
endif()
file(WRITE "${HLSL}" "${text}")
