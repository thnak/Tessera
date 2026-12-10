// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/platform/platform_caps.hpp"

#include <cstdint>
#include <string_view>

// Stage tiers and their selection (ADR-126 slice 2, docs/design/stage/tiers-and-resources.md
// section 6). A tier is a Stage fidelity level, not the ISA tier of ADR-119.

namespace tessera::stage {

enum class Tier : std::uint8_t { poster = 0, low = 1, standard = 2, high = 3 };

[[nodiscard]] std::string_view tier_name(Tier tier) noexcept;
// Accepts the names poster, low, standard, high and the digits 0 to 3. False for anything else.
[[nodiscard]] bool parse_tier(std::string_view text, Tier& out) noexcept;

// What the render device can do, as flags. The capability, never the backend name, is the
// authority. Filled by the renderer from the RHI capability fields once they exist; tests inject
// it.
struct StageDeviceCaps {
    bool depth_attachment = false;
    bool indexed_draw = false;
    bool instanced_indexed_draw = false;
    bool depth_msaa4 = false;
    bool sampled_depth = false;
    bool half_float_target = false;
    bool cube_maps = false;
    // True only when the capability set is known to be complete; false means "not probed".
    [[nodiscard]] constexpr bool supports(Tier tier) const noexcept {
        switch (tier) {
        case Tier::poster:
            return true;
        case Tier::low:
            return depth_attachment && indexed_draw;
        case Tier::standard:
            return supports(Tier::low) && instanced_indexed_draw && depth_msaa4;
        case Tier::high:
            return supports(Tier::standard) && sampled_depth && half_float_target && cube_maps;
        }
        return false;
    }
};

// The per-tier budgets the validator checks (design table 6.1). A scene over them is simplified at
// run time, not rejected.
struct TierBudget {
    std::uint32_t triangles = 0;
    std::uint32_t draw_calls = 0;
    std::uint32_t texture_side = 0;
    std::uint32_t textures_live = 0;
    std::uint64_t gpu_bytes = 0;
    std::uint32_t lights = 0;
    std::uint32_t frame_cap_hz = 0; // 0: on interaction only
};

[[nodiscard]] TierBudget tier_budget(Tier tier) noexcept;

// What the author declared: the range and the preferred tier, all within poster..high.
struct TierRequest {
    Tier min_tier = Tier::poster;
    Tier max_tier = Tier::high;
    Tier preferred = Tier::high;
};

struct TierInputs {
    platform::PlatformCaps platform{};
    StageDeviceCaps device{};
    bool memory_pressure_high = false;
};

struct TierChoice {
    Tier tier = Tier::poster;
    // The best tier the device and platform allow before the author's range was applied.
    Tier available = Tier::poster;
    // The best available tier is below the author's minTier: the Stage shows Tier 0 and fires
    // onTierUnmet once per mount.
    bool min_unmet = false;
};

// A pure function: the same inputs always choose the same tier. Never in the frame path.
// Software, none and an unprobed (unknown) GPU class choose Tier 0; a virtual GPU caps at Tier 1;
// an integrated GPU is Tier 1, or Tier 2 with mid or high memory; a discrete GPU is Tier 3 (or the
// best its capabilities allow); low memory caps at Tier 1; Wasm caps at Tier 2; memory pressure
// demotes one tier. A tier is only chosen when the device capabilities support it.
[[nodiscard]] TierChoice choose_tier(const TierInputs& inputs, const TierRequest& request) noexcept;

// Demotes one tier at a time after the frame time stayed over budget for a sustained window, never
// below the author's minTier (below it the caller shows Tier 0). There is no automatic promotion: a
// promotion is an explicit re-evaluation (device or window changed), so a Stage never flaps.
class TierGovernor {
public:
    TierGovernor(Tier start, Tier floor, double budget_ms, double window_seconds) noexcept
        : tier_(start),
          floor_(floor),
          budget_ms_(budget_ms),
          window_s_(window_seconds) {}

    // `now_seconds` comes from the runtime clock (a ManualClock in tests). Returns true when the
    // tier was demoted by this observation.
    bool observe(double frame_ms, double now_seconds) noexcept;
    void reset(Tier tier) noexcept {
        tier_ = tier;
        over_since_ = -1.0;
    }
    [[nodiscard]] Tier tier() const noexcept {
        return tier_;
    }

private:
    Tier tier_;
    Tier floor_;
    double budget_ms_;
    double window_s_;
    double over_since_ = -1.0;
};

} // namespace tessera::stage
