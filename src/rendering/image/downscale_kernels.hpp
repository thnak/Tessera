// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/platform/isa.hpp"
#include "tessera/rendering/image/image_loader.hpp"

#include <cstddef>
#include <cstdint>

// The x86 kernels exist only on x86-64 and only for the tiers the build options keep
// (TESSERA_ISA_*, docs/specs/platform-caps-v1.md); the dispatcher falls back to what remains.
#define TESSERA_DOWNSCALE_X86 TESSERA_ISA_FAMILY_X86

namespace tessera::rendering::image {

// Instruction sets `downscale_box` can run its inner loop on. Every one produces the same bytes
// (integer arithmetic only), so the choice is speed, never output; `portable` is the reference.
enum class DownscaleIsa : std::uint8_t { portable, sse2, avx2, avx512 };

[[nodiscard]] const char* isa_name(DownscaleIsa isa) noexcept;

// True when this build carries a kernel for `isa` and this CPU and OS can run it (`portable`
// always). The probe lives in the capability registry (tessera::platform, ADR-119): x86 sets are
// found with CPUID and XGETBV, so a CPU whose OS has not enabled the wide registers is reported as
// unsupported, and TESSERA_FORCE_PORTABLE=1 reports every non-portable set as unsupported.
[[nodiscard]] bool isa_supported(DownscaleIsa isa) noexcept;

// The widest supported set. Cheap enough to call per image: the probe runs once in the registry.
[[nodiscard]] DownscaleIsa best_isa() noexcept;

// `downscale_box` on a chosen instruction set; an unsupported `isa` runs `portable`. Exists so a
// test can hold every kernel to the same bytes and a benchmark can compare them.
[[nodiscard]] DecodedImage downscale_box_with(DownscaleIsa isa, const DecodedImage& source,
                                              std::uint32_t width, std::uint32_t height);

// A kernel adds one source row into four planar u32 accumulators (red*alpha, green*alpha,
// blue*alpha, alpha), each `stride` entries apart: `planes[c * stride + x]` for pixel x. Values
// are at most 255 * 255, so a plane entry stays below 2^32 for up to 65536 accumulated texels.
using AccumulateRowFn = void (*)(const std::uint8_t* rgba_row, std::uint32_t* planes,
                                 std::size_t stride, std::size_t pixels);

// The scalar loop over pixels [first, pixels), which is also every SIMD kernel's tail.
void accumulate_row_scalar(const std::uint8_t* rgba_row, std::uint32_t* planes, std::size_t stride,
                           std::size_t first, std::size_t pixels) noexcept;

#if TESSERA_DOWNSCALE_X86 && TESSERA_ISA_SSE2
void accumulate_row_sse2(const std::uint8_t* rgba_row, std::uint32_t* planes, std::size_t stride,
                         std::size_t pixels);
#endif
#if TESSERA_DOWNSCALE_X86 && TESSERA_ISA_AVX2
void accumulate_row_avx2(const std::uint8_t* rgba_row, std::uint32_t* planes, std::size_t stride,
                         std::size_t pixels);
#endif
#if TESSERA_DOWNSCALE_X86 && TESSERA_ISA_AVX512
void accumulate_row_avx512(const std::uint8_t* rgba_row, std::uint32_t* planes, std::size_t stride,
                           std::size_t pixels);
#endif

} // namespace tessera::rendering::image
