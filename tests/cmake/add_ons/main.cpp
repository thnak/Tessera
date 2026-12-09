// SPDX-License-Identifier: MIT

// Reached through the add-on contributions: `acme/glow.hpp` (native.include), `acme_glow()`
// (native.sources), the SPIR-V glslc wrote for the add-on shader, and the add-on asset bundle.

#include "acme/glow.hpp"
#include "add_on_fixture_add_on_assets.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>

namespace {

constexpr std::uint32_t kGlowVert[] =
#include "add_on_shaders/acme.glow/glow.vert.spv.inc"
    ;
constexpr std::uint32_t kGlowFrag[] =
#include "add_on_shaders/acme.glow/glow.frag.spv.inc"
    ;

constexpr std::uint32_t kSpirvMagic = 0x07230203U;

} // namespace

int main() {
    int failures = 0;
    if (acme_glow() != 42) {
        tessera::testing::err() << "FAIL: native source not linked\n";
        ++failures;
    }
    if (kGlowVert[0] != kSpirvMagic || kGlowFrag[0] != kSpirvMagic) {
        tessera::testing::err() << "FAIL: shader is not SPIR-V\n";
        ++failures;
    }
    const auto bundle = add_on_fixture_add_on_assets::bundle();
    if (!bundle.contains("icons/a.svg") || !bundle.contains("icons/nested/n.svg") ||
        !bundle.contains("fonts/f.txt") || bundle.contains("icons")) {
        tessera::testing::err() << "FAIL: add-on assets missing from the embedded set\n";
        ++failures;
    }
    return failures == 0 ? 0 : 1;
}
