// SPDX-License-Identifier: MIT
//
// The x86-64 CPU probe. Selected by CMake when the target is x86-64 (cpu_other.cpp otherwise).

#include "caps_probe.hpp"

#if TESSERA_ISA_FAMILY_X86

#include <immintrin.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace tessera::platform::detail {

IsaSet probe_hardware_isas() noexcept {
    // SSE2 is part of the x86-64 baseline.
    IsaSet set = IsaSet{}.with(Isa::sse2);
    bool avx2 = false;
    bool avx512 = false;
#if defined(_MSC_VER)
    int info[4] = {};
    __cpuid(info, 0);
    if (info[0] >= 7) {
        __cpuid(info, 1);
        const bool os_xsave = ((info[2] >> 27) & 1) != 0;
        const bool avx = ((info[2] >> 28) & 1) != 0;
        if (os_xsave && avx) {
            // XCR0: bits 1-2 are the XMM/YMM state, bits 5-7 the opmask and ZMM state; without them
            // the OS does not preserve the registers across a context switch and the CPU flag
            // alone is not enough.
            const unsigned long long xcr0 = _xgetbv(0);
            const bool ymm = (xcr0 & 0x6U) == 0x6U;
            const bool zmm = (xcr0 & 0xE0U) == 0xE0U;
            __cpuidex(info, 7, 0);
            avx2 = ymm && ((info[1] >> 5) & 1) != 0;
            avx512 = avx2 && zmm && ((info[1] >> 16) & 1) != 0 && ((info[1] >> 30) & 1) != 0;
        }
    }
#else
    __builtin_cpu_init();
    avx2 = __builtin_cpu_supports("avx2") != 0;
    avx512 = __builtin_cpu_supports("avx512f") != 0 && __builtin_cpu_supports("avx512bw") != 0;
#endif
    if (avx2) {
        set = set.with(Isa::avx2);
    }
    if (avx512) {
        set = set.with(Isa::avx512);
    }
    return set;
}

} // namespace tessera::platform::detail

#endif // TESSERA_ISA_FAMILY_X86
