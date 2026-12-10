// SPDX-License-Identifier: MIT
//
// The capability registry (ADR-119): classification, the ISA set algebra, requirement checks, the
// fake-caps seam (it narrows what executes and never widens it), the one-shot GPU publication and
// the TESSERA_FORCE_PORTABLE override. No wall clock, no real hardware assumption: every
// expectation about the machine is stated against a value the test built.
//
// `--expect-forced` is the env-override case: ctest runs this binary a second time with
// TESSERA_FORCE_PORTABLE=1 and the detected caps must say so.

#include "tessera/platform/capability_requirement.hpp"
#include "tessera/platform/platform_caps.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/fake_platform_caps.hpp"

#include <cstring>

namespace {

namespace platform = tessera::platform;
namespace testing = tessera::testing;

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "platform_caps: " << message << "\n";
        ++g_failures;
    }
}

static_assert(noexcept(platform::platform_caps()), "the query path must not throw");
static_assert(platform::classify_memory(0) == platform::MemoryClass::unknown);
static_assert(platform::classify_memory(2ULL << 30) == platform::MemoryClass::low);
static_assert(platform::classify_memory((3ULL << 30) - 1) == platform::MemoryClass::low);
static_assert(platform::classify_memory(3ULL << 30) == platform::MemoryClass::mid);
static_assert(platform::classify_memory(7ULL << 30) == platform::MemoryClass::mid);
static_assert(platform::classify_memory(8ULL << 30) == platform::MemoryClass::high);

void isa_set_algebra() {
    using platform::Isa;
    using platform::IsaSet;
    constexpr IsaSet two = IsaSet{}.with(Isa::sse2).with(Isa::avx2);
    static_assert(two.has(Isa::sse2) && two.has(Isa::avx2) && !two.has(Isa::avx512));
    static_assert(IsaSet{}.empty() && !two.empty());
    static_assert(two.intersect(IsaSet::of(Isa::avx2)) == IsaSet::of(Isa::avx2));
    static_assert(two.missing(IsaSet::of(Isa::avx512)) == IsaSet::of(Isa::avx512));
    static_assert(two.missing(IsaSet::of(Isa::sse2)).empty());
    expect(std::strcmp(platform::isa_name(Isa::avx512), "avx512") == 0, "isa_name");
    // The build options narrow the compiled set: nothing outside the options appears in it.
    expect(platform::compiled_isas().has(Isa::avx512) ==
               (TESSERA_ISA_FAMILY_X86 && TESSERA_ISA_AVX512),
           "compiled set follows TESSERA_ISA_AVX512");
    expect(platform::compiled_isas().has(Isa::avx2) == (TESSERA_ISA_FAMILY_X86 && TESSERA_ISA_AVX2),
           "compiled set follows TESSERA_ISA_AVX2");
}

void usable_requires_compiled_hardware_and_no_force() {
    using platform::Isa;
    platform::PlatformCaps caps;
    caps.hardware_isas = platform::IsaSet{}.with(Isa::sse2).with(Isa::avx2).with(Isa::avx512);
    expect(caps.isa_usable(Isa::portable), "portable is always usable");
    expect(caps.isa_usable(Isa::avx2) == platform::compiled_isas().has(Isa::avx2),
           "usable = hardware and compiled");
    caps.hardware_isas = {};
    expect(!caps.isa_usable(Isa::sse2), "a tier the CPU lacks is not usable");
    caps.hardware_isas = platform::IsaSet{}.with(Isa::sse2).with(Isa::avx2).with(Isa::avx512);
    caps.force_portable = true;
    expect(!caps.isa_usable(Isa::sse2) && !caps.isa_usable(Isa::avx2) &&
               !caps.isa_usable(Isa::avx512) && caps.isa_usable(Isa::portable),
           "force_portable leaves only the reference");
}

void detection_is_stable_and_flagged() {
    const platform::PlatformCaps first = platform::detected_platform_caps();
    const platform::PlatformCaps second = platform::detected_platform_caps();
    expect(first.arch == second.arch && first.hardware_isas == second.hardware_isas &&
               first.memory == second.memory && first.logical_cores == second.logical_cores,
           "detection runs once: two reads agree");
    expect(first.logical_cores >= 1, "at least one logical core is reported");
    const platform::PlatformCaps forced = platform::detect_platform_caps(true);
    expect(forced.force_portable && !forced.isa_usable(platform::Isa::sse2),
           "detect_platform_caps(true) forces the portable path");
    expect(!platform::detect_platform_caps(false).force_portable, "no force when not asked");
#if TESSERA_ISA_FAMILY_X86
    expect(first.arch == platform::CpuArch::x86_64, "x86-64 build reports x86-64");
    expect(first.hardware_isas.has(platform::Isa::sse2), "SSE2 is the x86-64 baseline");
#endif
}

void fake_caps_seam() {
    const platform::PlatformCaps real = platform::platform_caps();
    {
        platform::PlatformCaps phone = testing::fake_desktop_caps();
        phone.memory = platform::MemoryClass::low;
        phone.clipboard = platform::Availability::absent;
        const testing::ScopedPlatformCaps scope(phone);
        const platform::PlatformCaps seen = platform::platform_caps();
        expect(seen.memory == platform::MemoryClass::low &&
                   seen.clipboard == platform::Availability::absent,
               "injected caps are what platform_caps() reports");
        {
            platform::PlatformCaps inner = phone;
            inner.memory = platform::MemoryClass::high;
            const testing::ScopedPlatformCaps nested(inner);
            expect(platform::platform_caps().memory == platform::MemoryClass::high,
                   "a nested scope wins");
        }
        expect(platform::platform_caps().memory == platform::MemoryClass::low,
               "the outer scope is restored when the inner one ends");
        expect(platform::detected_platform_caps().memory == real.memory,
               "detected_platform_caps ignores injection");
    }
    expect(platform::platform_caps().memory == real.memory &&
               platform::platform_caps().hardware_isas == real.hardware_isas,
           "removing the scope restores the real caps");
}

void injection_narrows_never_widens() {
    using platform::Isa;
    platform::PlatformCaps none = testing::fake_desktop_caps();
    none.hardware_isas = {};
    {
        const testing::ScopedPlatformCaps scope(none);
        expect(!platform::isa_can_execute(Isa::sse2) && !platform::isa_can_execute(Isa::avx2) &&
                   !platform::isa_can_execute(Isa::avx512),
               "a fake without tiers narrows execution to portable");
        expect(platform::isa_can_execute(Isa::portable), "portable always executes");
    }
    platform::PlatformCaps everything = testing::fake_desktop_caps();
    everything.hardware_isas = everything.hardware_isas.with(Isa::avx512).with(Isa::neon);
    const bool real_avx512 = platform::detected_platform_caps().isa_usable(Isa::avx512);
    const bool real_neon = platform::detected_platform_caps().isa_usable(Isa::neon);
    {
        const testing::ScopedPlatformCaps scope(everything);
        expect(platform::isa_can_execute(Isa::avx512) == real_avx512,
               "a fake claiming AVX-512 cannot make the host execute it");
        expect(platform::isa_can_execute(Isa::neon) == real_neon,
               "a fake claiming NEON cannot make the host execute it");
    }
}

void requirements() {
    using platform::CapabilityGap;
    using platform::CapabilityRequirement;
    platform::PlatformCaps caps = testing::fake_desktop_caps();
    expect(platform::satisfies(caps, CapabilityRequirement{}), "an empty requirement is satisfied");

    CapabilityRequirement need;
    need.min_gpu = platform::GpuClass::discrete;
    expect(platform::satisfies(caps, need), "discrete meets discrete");
    caps.gpu = platform::GpuClass::integrated;
    expect(platform::has_gap(platform::capability_gaps(caps, need), CapabilityGap::gpu),
           "integrated is below discrete");
    caps.gpu = platform::GpuClass::software;
    need.min_gpu = platform::GpuClass::software;
    expect(platform::satisfies(caps, need), "software meets a software minimum");
    caps.gpu = platform::GpuClass::none;
    expect(!platform::satisfies(caps, need), "a headless machine fails a software minimum");
    caps.gpu = platform::GpuClass::unknown;
    expect(platform::satisfies(caps, need),
           "an unpublished GPU class passes (not provably absent)");

    caps = testing::fake_desktop_caps();
    CapabilityRequirement memory;
    memory.min_memory = platform::MemoryClass::mid;
    caps.memory = platform::MemoryClass::low;
    expect(platform::has_gap(platform::capability_gaps(caps, memory), CapabilityGap::memory),
           "low memory fails a mid minimum");
    caps.memory = platform::MemoryClass::unknown;
    expect(platform::satisfies(caps, memory), "unknown memory passes");

    caps = testing::fake_desktop_caps();
    CapabilityRequirement flags;
    flags.clipboard = flags.audio_output = flags.audio_input = flags.camera = true;
    expect(platform::satisfies(caps, flags), "present flags satisfy");
    caps.camera = platform::Availability::absent;
    caps.clipboard = platform::Availability::unknown;
    const std::uint8_t gaps = platform::capability_gaps(caps, flags);
    expect(gaps == static_cast<std::uint8_t>(CapabilityGap::camera),
           "only the absent flag is a gap; unknown passes");

    CapabilityRequirement isa;
    isa.isas = platform::IsaSet::of(platform::Isa::avx512);
    caps = testing::fake_desktop_caps(); // sse2 + avx2 only
    expect(platform::has_gap(platform::capability_gaps(caps, isa), CapabilityGap::isa),
           "a required tier the CPU lacks is a gap");
}

void gpu_publication_is_one_shot() {
    {
        const testing::ScopedPlatformCaps scope(testing::fake_desktop_caps());
        platform::publish_gpu_class(platform::GpuClass::software);
    }
    expect(platform::detected_platform_caps().gpu == platform::GpuClass::unknown,
           "a publication while caps are injected is ignored");
    platform::publish_gpu_class(platform::GpuClass::discrete);
    platform::publish_gpu_class(platform::GpuClass::software);
    expect(platform::detected_platform_caps().gpu == platform::GpuClass::discrete,
           "the first published class wins and stays");
    expect(platform::platform_caps().gpu == platform::GpuClass::discrete,
           "platform_caps reports the published class");
}

void forced_by_environment() {
    const platform::PlatformCaps caps = platform::detected_platform_caps();
    expect(caps.force_portable, "TESSERA_FORCE_PORTABLE=1 forces the portable path");
    expect(!caps.isa_usable(platform::Isa::sse2) && !caps.isa_usable(platform::Isa::avx2) &&
               !caps.isa_usable(platform::Isa::avx512),
           "no wide tier is usable under the override");
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--expect-forced") == 0) {
        forced_by_environment();
    } else {
        isa_set_algebra();
        usable_requires_compiled_hardware_and_no_force();
        detection_is_stable_and_flagged();
        fake_caps_seam();
        injection_narrows_never_widens();
        requirements();
        gpu_publication_is_one_shot();
    }
    if (g_failures == 0) {
        tessera::testing::out() << "platform_caps: ok\n";
    }
    return g_failures == 0 ? 0 : 1;
}
