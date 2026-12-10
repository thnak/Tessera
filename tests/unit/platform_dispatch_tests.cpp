// SPDX-License-Identifier: MIT
//
// ISA dispatch through the capability registry (ADR-119): the downscale picks its kernel from
// platform_caps(), a forced-portable or narrowed machine picks a narrower kernel, and every choice
// produces the same bytes as the portable reference. `--expect-forced` is the env-override case
// (ctest sets TESSERA_FORCE_PORTABLE=1): the process-wide detection alone must select portable.

#include "tessera/testing/err_stream.hpp"
#include "downscale_kernels.hpp"
#include "tessera/platform/platform_caps.hpp"
#include "tessera/testing/fake_platform_caps.hpp"

#include <cstdint>
#include <cstring>

namespace {

namespace image = tessera::rendering::image;
namespace platform = tessera::platform;
namespace testing = tessera::testing;

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "platform_dispatch: " << message << "\n";
        ++g_failures;
    }
}

image::DecodedImage make_source(std::uint32_t width, std::uint32_t height) {
    image::DecodedImage img;
    img.width = width;
    img.height = height;
    img.source_width = width;
    img.source_height = height;
    img.rgba.resize(static_cast<std::size_t>(width) * height * 4U);
    std::uint32_t state = 0x1234567U ^ (width * 131U + height);
    for (std::uint8_t& byte : img.rgba) {
        state = state * 1664525U + 1013904223U;
        byte = static_cast<std::uint8_t>(state >> 24);
    }
    return img;
}

void forced_by_environment() {
    expect(image::best_isa() == image::DownscaleIsa::portable,
           "TESSERA_FORCE_PORTABLE=1 selects the portable kernel");
    expect(!image::isa_supported(image::DownscaleIsa::sse2) &&
               !image::isa_supported(image::DownscaleIsa::avx2) &&
               !image::isa_supported(image::DownscaleIsa::avx512),
           "no wide kernel is supported under the override");
}

void dispatch_follows_caps_and_output_never_changes() {
    // Odd sizes on purpose: vector bodies, tails and the tile path all run.
    const image::DecodedImage source = make_source(301, 77);
    const image::DecodedImage reference =
        image::downscale_box_with(image::DownscaleIsa::portable, source, 97, 31);

    // The real machine: whatever best_isa picks is byte-identical to the reference.
    expect(image::downscale_box(source, 97, 31).rgba == reference.rgba,
           "the dispatched kernel matches the portable reference");

    platform::PlatformCaps forced = testing::fake_desktop_caps();
    forced.force_portable = true;
    {
        const testing::ScopedPlatformCaps scope(forced);
        expect(image::best_isa() == image::DownscaleIsa::portable,
               "a forced-portable machine dispatches portable");
        expect(image::downscale_box(source, 97, 31).rgba == reference.rgba,
               "forced portable produces the reference bytes");
    }

    platform::PlatformCaps bare = testing::fake_desktop_caps();
    bare.hardware_isas = {};
    {
        const testing::ScopedPlatformCaps scope(bare);
        expect(image::best_isa() == image::DownscaleIsa::portable,
               "a machine with no tiers dispatches portable");
        expect(image::downscale_box(source, 97, 31).rgba == reference.rgba,
               "no tiers produces the reference bytes");
    }

    // A machine that claims only SSE2: the dispatcher never picks a wider kernel than that, and
    // never one the real CPU lacks.
    platform::PlatformCaps sse_only = testing::fake_desktop_caps();
    sse_only.hardware_isas = platform::IsaSet::of(platform::Isa::sse2);
    {
        const testing::ScopedPlatformCaps scope(sse_only);
        const image::DownscaleIsa chosen = image::best_isa();
        expect(chosen == image::DownscaleIsa::portable || chosen == image::DownscaleIsa::sse2,
               "an SSE2-only machine never dispatches AVX");
        expect(image::downscale_box(source, 97, 31).rgba == reference.rgba,
               "the SSE2-only choice produces the reference bytes");
    }

    // Every tier the real machine can run, one by one, against the reference.
    for (const image::DownscaleIsa isa :
         {image::DownscaleIsa::sse2, image::DownscaleIsa::avx2, image::DownscaleIsa::avx512}) {
        if (image::isa_supported(isa)) {
            expect(image::downscale_box_with(isa, source, 97, 31).rgba == reference.rgba,
                   "a supported tier matches the reference");
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--expect-forced") == 0) {
        forced_by_environment();
    } else {
        dispatch_follows_caps_and_output_never_changes();
    }
    if (g_failures == 0) {
        tessera::testing::out() << "platform_dispatch: ok\n";
    }
    return g_failures == 0 ? 0 : 1;
}
