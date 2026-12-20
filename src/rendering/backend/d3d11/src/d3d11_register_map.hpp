// SPDX-License-Identifier: MIT
//
// Slots of the portable shader interface (cmake/TesseraShaderCross.cmake), shared by the command
// list and the blit: records at t0, the sampled image at t1, its sampler at s2, push constants at
// b0.
#pragma once

#include <d3d11.h>

namespace tessera::rendering::d3d11 {

inline constexpr UINT kStorageRegister = 0;
inline constexpr UINT kTextureRegister = 1;
inline constexpr UINT kSamplerRegister = 2;

} // namespace tessera::rendering::d3d11
