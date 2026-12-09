// SPDX-License-Identifier: MIT
//
// The CPU probe for every architecture without a runtime-detected tier: AArch64 has NEON in its
// baseline, WebAssembly has SIMD only when the module was compiled for it, and the rest report no
// tier (so every dispatcher takes its portable path).

#include "caps_probe.hpp"

#if !TESSERA_ISA_FAMILY_X86

namespace tessera::platform::detail {

IsaSet probe_hardware_isas() noexcept {
    IsaSet set;
#if defined(__aarch64__) || defined(_M_ARM64)
    set = set.with(Isa::neon);
#endif
#if defined(__wasm_simd128__)
    set = set.with(Isa::wasm_simd128);
#endif
    return set;
}

} // namespace tessera::platform::detail

#endif // !TESSERA_ISA_FAMILY_X86
