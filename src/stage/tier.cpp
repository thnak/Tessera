// SPDX-License-Identifier: MIT

#include "tessera/stage/tier.hpp"

#include <algorithm>

namespace tessera::stage {

std::string_view tier_name(Tier tier) noexcept {
    switch (tier) {
    case Tier::poster:
        return "poster";
    case Tier::low:
        return "low";
    case Tier::standard:
        return "standard";
    case Tier::high:
        return "high";
    }
    return "poster";
}

bool parse_tier(std::string_view text, Tier& out) noexcept {
    constexpr Tier all[] = {Tier::poster, Tier::low, Tier::standard, Tier::high};
    for (const Tier t : all) {
        if (text == tier_name(t) ||
            (text.size() == 1 && text[0] == static_cast<char>('0' + static_cast<int>(t)))) {
            out = t;
            return true;
        }
    }
    return false;
}

TierBudget tier_budget(Tier tier) noexcept {
    constexpr std::uint64_t mib = 1ULL << 20;
    switch (tier) {
    case Tier::poster:
        return {2000, 0, 0, 0, 0, 0, 0};
    case Tier::low:
        return {100000, 64, 1024, 16, 48 * mib, 4, 30};
    case Tier::standard:
        return {500000, 256, 2048, 32, 128 * mib, 8, 60};
    case Tier::high:
        return {2000000, 1024, 4096, 64, 256 * mib, 128, 0};
    }
    return {};
}

namespace {

Tier from_int(int v) noexcept {
    return static_cast<Tier>(std::clamp(v, 0, 3));
}

// The highest tier the platform class, memory and platform allow, before capabilities.
Tier class_cap(const platform::PlatformCaps& p) noexcept {
    Tier cap = Tier::poster;
    switch (p.gpu) {
    case platform::GpuClass::unknown:
    case platform::GpuClass::none:
    case platform::GpuClass::software:
        cap = Tier::poster;
        break;
    case platform::GpuClass::virtual_gpu:
        cap = Tier::low;
        break;
    case platform::GpuClass::integrated:
        cap = (p.memory == platform::MemoryClass::mid || p.memory == platform::MemoryClass::high)
                  ? Tier::standard
                  : Tier::low;
        break;
    case platform::GpuClass::discrete:
        cap = Tier::high;
        break;
    }
    if (p.memory == platform::MemoryClass::low && cap > Tier::low) {
        cap = Tier::low;
    }
    if (p.arch == platform::CpuArch::wasm32 && cap > Tier::standard) {
        cap = Tier::standard;
    }
    return cap;
}

} // namespace

TierChoice choose_tier(const TierInputs& in, const TierRequest& req) noexcept {
    Tier best = class_cap(in.platform);
    while (best > Tier::poster && !in.device.supports(best)) {
        best = from_int(static_cast<int>(best) - 1);
    }
    if (in.memory_pressure_high && best > Tier::poster) {
        best = from_int(static_cast<int>(best) - 1);
    }
    TierChoice out;
    out.available = best;
    Tier chosen = std::min({best, req.preferred, req.max_tier});
    if (chosen < req.min_tier) {
        out.min_unmet = true;
        chosen = Tier::poster;
    }
    out.tier = chosen;
    return out;
}

bool TierGovernor::observe(double frame_ms, double now_seconds) noexcept {
    if (frame_ms <= budget_ms_) {
        over_since_ = -1.0;
        return false;
    }
    if (over_since_ < 0.0) {
        over_since_ = now_seconds;
        return false;
    }
    if (now_seconds - over_since_ >= window_s_ && tier_ > floor_) {
        tier_ = from_int(static_cast<int>(tier_) - 1);
        over_since_ = -1.0; // a new window must elapse before the next step down
        return true;
    }
    return false;
}

} // namespace tessera::stage
