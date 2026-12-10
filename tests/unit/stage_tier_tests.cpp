// SPDX-License-Identifier: MIT

#include "tessera/stage/tier.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/fake_platform_caps.hpp"

// Stage tier selection (ADR-126 slice 2): the table-driven choose_tier over fake capabilities,
// clamping into the author's range, the minTier fallback and the governor's demotion with
// hysteresis.

namespace {

using namespace tessera::stage;
namespace plat = tessera::platform;

int g_failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        tessera::testing::err() << "stage_tier: FAIL " << what << "\n";
    }
}

StageDeviceCaps full_caps() {
    StageDeviceCaps c;
    c.depth_attachment = c.indexed_draw = c.instanced_indexed_draw = c.depth_msaa4 = true;
    c.sampled_depth = c.half_float_target = c.cube_maps = true;
    return c;
}

StageDeviceCaps tier2_caps() {
    StageDeviceCaps c = full_caps();
    c.sampled_depth = c.half_float_target = c.cube_maps = false;
    return c;
}

StageDeviceCaps tier1_caps() {
    StageDeviceCaps c;
    c.depth_attachment = c.indexed_draw = true;
    return c;
}

TierInputs inputs(plat::GpuClass gpu, plat::MemoryClass mem, StageDeviceCaps caps,
                  plat::CpuArch arch = plat::CpuArch::x86_64) {
    TierInputs in;
    in.platform = tessera::testing::fake_desktop_caps();
    in.platform.gpu = gpu;
    in.platform.memory = mem;
    in.platform.arch = arch;
    in.device = caps;
    return in;
}

struct Row {
    const char* name;
    plat::GpuClass gpu;
    plat::MemoryClass mem;
    StageDeviceCaps caps;
    Tier expected;
};

void test_table() {
    using G = plat::GpuClass;
    using M = plat::MemoryClass;
    const Row rows[] = {
        {"software", G::software, M::high, full_caps(), Tier::poster},
        {"none", G::none, M::high, full_caps(), Tier::poster},
        {"unprobed", G::unknown, M::high, full_caps(), Tier::poster},
        {"virtual caps at low", G::virtual_gpu, M::high, full_caps(), Tier::low},
        {"integrated, mid memory", G::integrated, M::mid, full_caps(), Tier::standard},
        {"integrated, low memory", G::integrated, M::low, full_caps(), Tier::low},
        {"integrated, mid memory, tier 1 caps only", G::integrated, M::mid, tier1_caps(),
         Tier::low},
        {"discrete, all caps", G::discrete, M::high, full_caps(), Tier::high},
        {"discrete, no sampled depth", G::discrete, M::high, tier2_caps(), Tier::standard},
        {"discrete, low memory", G::discrete, M::low, full_caps(), Tier::low},
        {"discrete, no caps at all", G::discrete, M::high, StageDeviceCaps{}, Tier::poster},
    };
    for (const Row& r : rows) {
        const TierChoice c = choose_tier(inputs(r.gpu, r.mem, r.caps), TierRequest{});
        if (c.tier != r.expected || c.min_unmet) {
            ++g_failures;
            tessera::testing::err()
                << "stage_tier: FAIL row '" << r.name << "' chose " << tier_name(c.tier) << "\n";
        }
    }
    const TierChoice wasm = choose_tier(
        inputs(G::discrete, M::high, full_caps(), plat::CpuArch::wasm32), TierRequest{});
    expect(wasm.tier == Tier::standard, "wasm caps at standard");
    TierInputs pressure = inputs(G::discrete, M::high, full_caps());
    pressure.memory_pressure_high = true;
    expect(choose_tier(pressure, TierRequest{}).tier == Tier::standard,
           "memory pressure demotes one tier");
    pressure.platform.gpu = G::software;
    expect(choose_tier(pressure, TierRequest{}).tier == Tier::poster,
           "pressure never goes below poster");
}

void test_request() {
    const TierInputs in = inputs(plat::GpuClass::discrete, plat::MemoryClass::high, full_caps());
    TierRequest r;
    r.max_tier = Tier::standard;
    expect(choose_tier(in, r).tier == Tier::standard, "clamped to maxTier");
    r = {};
    r.preferred = Tier::low;
    TierChoice c = choose_tier(in, r);
    expect(c.tier == Tier::low && c.available == Tier::high, "preferred below the best is honored");
    r = {};
    r.min_tier = Tier::standard;
    const TierInputs weak = inputs(plat::GpuClass::integrated, plat::MemoryClass::low, full_caps());
    c = choose_tier(weak, r);
    expect(c.tier == Tier::poster && c.min_unmet && c.available == Tier::low,
           "below minTier shows poster and reports it");
    expect(choose_tier(in, r).tier == Tier::high && !choose_tier(in, r).min_unmet, "minTier met");
    // Determinism: the same inputs always give the same answer.
    expect(choose_tier(in, TierRequest{}).tier == choose_tier(in, TierRequest{}).tier,
           "deterministic");
}

void test_scoped_caps() {
    plat::PlatformCaps caps = tessera::testing::fake_desktop_caps();
    caps.gpu = plat::GpuClass::software;
    const tessera::testing::ScopedPlatformCaps scope(caps);
    TierInputs in;
    in.platform = plat::platform_caps();
    in.device = full_caps();
    expect(choose_tier(in, TierRequest{}).tier == Tier::poster,
           "an injected software GPU class chooses Tier 0");
}

void test_governor() {
    TierGovernor g(Tier::high, Tier::low, 16.7, 2.0);
    expect(!g.observe(10.0, 0.0), "under budget");
    expect(!g.observe(30.0, 1.0), "first slow frame starts the window");
    expect(!g.observe(30.0, 2.5), "window not yet elapsed");
    expect(g.observe(30.0, 3.0) && g.tier() == Tier::standard,
           "sustained over budget demotes one tier");
    expect(!g.observe(30.0, 3.1), "a new window is required for the next step");
    expect(!g.observe(10.0, 4.0), "recovery resets the window");
    expect(!g.observe(30.0, 5.0) && !g.observe(30.0, 6.9), "window restarts after a good frame");
    expect(g.observe(30.0, 7.0) && g.tier() == Tier::low, "second demotion");
    expect(!g.observe(30.0, 8.0) && !g.observe(30.0, 20.0) && g.tier() == Tier::low,
           "never below the floor");
    g.reset(Tier::high);
    expect(g.tier() == Tier::high, "explicit re-evaluation can promote");
}

void test_names() {
    Tier t = Tier::high;
    expect(parse_tier("poster", t) && t == Tier::poster, "poster");
    expect(parse_tier("2", t) && t == Tier::standard, "digit");
    expect(parse_tier("high", t) && t == Tier::high, "high");
    expect(!parse_tier("ultra", t) && !parse_tier("4", t) && !parse_tier("", t), "rejects unknown");
    expect(tier_budget(Tier::poster).triangles == 2000 && tier_budget(Tier::poster).draw_calls == 0,
           "tier 0 budget");
    expect(tier_budget(Tier::standard).draw_calls == 256 &&
               tier_budget(Tier::high).triangles == 2000000,
           "budgets");
}

} // namespace

int main() {
    test_table();
    test_request();
    test_scoped_caps();
    test_governor();
    test_names();
    return g_failures == 0 ? 0 : 1;
}
