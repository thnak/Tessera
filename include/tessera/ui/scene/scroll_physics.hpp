// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

// Scroll physics profiles (docs/specs/scroll-and-gestures-v1.md section 3, issue #1861). The
// state machine is shared; the fling and overscroll constants are platform data. Android and Linux
// carry tuned data; Windows, macOS and iOS keep the neutral Default profile until their native-feel
// data is verified on hardware. An app may pass its own profile through `HostConfig` (an override
// wins over the selected platform).
namespace tessera::ui {

enum class ScrollPlatform : std::uint8_t {
    Default,
    Windows,
    Android,
    Linux,
};

struct ScrollPhysicsProfile {
    float fling_decay_per_ms = 0.998f; // v *= decay ^ dt_ms
    float fling_max_speed = 8000.0f;   // px/s
    float fling_min_speed = 20.0f;     // px/s, below this the fling stops
    float fling_edge_share = 0.2f;     // share of an edge fling handed to the spring
    float fling_edge_max_speed = 1500.0f;
    float overscroll_max_ratio = 0.12f; // of the scrollport, per axis
    float overscroll_max_px = 64.0f;
    float overscroll_stiffness = 220.0f;
    float overscroll_damping = 26.0f;
    // Under reduced motion the edge bounce is disabled and the fling uses this stronger decay, so
    // its travel is shortened without relying on wall time.
    float reduced_motion_fling_decay_per_ms = 0.99f;
    // False disables the stretch/spring edge visual entirely (profiles and app overrides).
    bool edge_bounce = true;

    [[nodiscard]] friend bool operator==(const ScrollPhysicsProfile&,
                                         const ScrollPhysicsProfile&) = default;
};

inline constexpr ScrollPhysicsProfile kDefaultScrollPhysics{};
inline constexpr ScrollPhysicsProfile kWindowsScrollPhysics{};
inline constexpr ScrollPhysicsProfile kAndroidScrollPhysics{
    .fling_decay_per_ms = 0.996f,
    .fling_max_speed = 6000.0f,
    .fling_min_speed = 30.0f,
    .fling_edge_share = 0.15f,
    .fling_edge_max_speed = 1200.0f,
    .overscroll_max_ratio = 0.10f,
    .overscroll_max_px = 48.0f,
    .overscroll_stiffness = 280.0f,
    .overscroll_damping = 32.0f,
    .reduced_motion_fling_decay_per_ms = 0.985f,
    .edge_bounce = true,
};
inline constexpr ScrollPhysicsProfile kLinuxScrollPhysics{
    .fling_decay_per_ms = 0.9975f,
    .fling_max_speed = 7000.0f,
    .fling_min_speed = 25.0f,
    .fling_edge_share = 0.20f,
    .fling_edge_max_speed = 1400.0f,
    .overscroll_max_ratio = 0.12f,
    .overscroll_max_px = 64.0f,
    .overscroll_stiffness = 200.0f,
    .overscroll_damping = 24.0f,
    .reduced_motion_fling_decay_per_ms = 0.99f,
    .edge_bounce = true,
};

// The platform the running process is on; macOS/iOS report Default until their profiles land.
[[nodiscard]] constexpr ScrollPlatform current_scroll_platform() noexcept {
#if defined(_WIN32)
    return ScrollPlatform::Windows;
#elif defined(__ANDROID__)
    return ScrollPlatform::Android;
#elif defined(__linux__)
    return ScrollPlatform::Linux;
#else
    return ScrollPlatform::Default;
#endif
}

// The profile for a selected platform (by reference to a static table entry).
[[nodiscard]] inline const ScrollPhysicsProfile&
scroll_physics_profile(ScrollPlatform platform) noexcept {
    switch (platform) {
    case ScrollPlatform::Default:
        return kDefaultScrollPhysics;
    case ScrollPlatform::Windows:
        return kWindowsScrollPhysics;
    case ScrollPlatform::Android:
        return kAndroidScrollPhysics;
    case ScrollPlatform::Linux:
        return kLinuxScrollPhysics;
    }
    return kDefaultScrollPhysics;
}

// App resolution: a non-null override wins; otherwise the selected platform's profile.
[[nodiscard]] inline ScrollPhysicsProfile
resolve_scroll_physics(ScrollPlatform platform,
                       const ScrollPhysicsProfile* override_profile = nullptr) noexcept {
    return override_profile != nullptr ? *override_profile : scroll_physics_profile(platform);
}

} // namespace tessera::ui
