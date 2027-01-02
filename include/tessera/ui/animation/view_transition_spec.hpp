// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/easing.hpp"

#include <cstdint>
#include <string_view>

namespace tessera::ui::animation {

// Vocabulary of the window-wide view transition (docs/specs/view-transitions-v1.md, ADR-035).

enum class ViewTransitionEffect : std::uint8_t {
    Crossfade,
    CircleReveal,
    Wipe,
    Slide,
};

// The window edge the new image is revealed from.
enum class WipeDirection : std::uint8_t {
    Left,
    Right,
    Up,
    Down,
};

enum class ViewTransitionOriginKind : std::uint8_t {
    Pointer,
    Center,
    Point,
};

struct ViewTransitionOrigin {
    ViewTransitionOriginKind kind = ViewTransitionOriginKind::Center;
    // Window coordinates in device-independent pixels; read only for `Point`.
    float x = 0.0f;
    float y = 0.0f;
};

enum class ViewTransitionDurationToken : std::uint8_t {
    Fast,
    Normal,
    Slow,
};

// fast=120 ms, normal=200 ms, slow=320 ms (spec section 3.1).
float view_transition_token_ms(ViewTransitionDurationToken token);

enum class ViewTransitionReducedMotion : std::uint8_t {
    Skip,
    Crossfade,
};

struct ViewTransitionSpec {
    ViewTransitionEffect effect = ViewTransitionEffect::Crossfade;
    WipeDirection wipe_direction = WipeDirection::Right;
    // `slide` runs the other way: the new image comes from the left. A navigator sets it on a pop.
    bool reverse = false;
    ViewTransitionOrigin origin;
    float duration_ms = 320.0f;
    // ease-in-out, the spec default.
    Easing easing{EasingKind::CubicBezier, 0.42f, 0.0f, 0.58f, 1.0f};
    ViewTransitionReducedMotion reduced_motion = ViewTransitionReducedMotion::Skip;
    // False when the Navigator route (or the caller) opted out of shared-element pairing
    // (element-transitions-v1 section 4.2); the root effect still runs.
    bool shared_elements = true;
};

// Why a transition ended without (or before the end of) its animation (spec section 11).
enum class ViewTransitionSkipReason : std::uint8_t {
    None,
    ReducedMotion,
    LowPower,
    Resize,
    Budget,
    Hidden,
    Error,
    Interrupted,
    UserSkip,
    // The compositor could not capture or compose the images (a presentable or multisampled frame
    // target, a size mismatch, no layer pipeline). Reported by the host through abort().
    Capture,
};

std::string_view view_transition_skip_reason_name(ViewTransitionSkipReason reason);

// Window facts the controller reads; the runtime refreshes them before each tick.
struct ViewTransitionEnvironment {
    float width = 0.0f;
    float height = 0.0f;
    float dpi_scale = 1.0f;
    bool visible = true;
    // Occluded by another window, or minimized: hidden from the user, skipped as `hidden`.
    bool occluded = false;
    bool minimized = false;
    bool reduced_motion = false;
    bool battery_saver = false;
    // Low power (element-transitions-v1 section 6): shared names are ignored and the root effect
    // runs as a crossfade; the transition itself still runs.
    bool low_power = false;
    // Opaque fold-posture token (for example 0 flat, 1 half-open, 2 open). A change while
    // composing skips as `resize`, because the hinge changes the effective window shape.
    std::uint32_t fold_posture = 0;
    // The most recent pointer-down or pointer-up position, for `Origin::Pointer`.
    bool has_pointer = false;
    float pointer_x = 0.0f;
    float pointer_y = 0.0f;
    // `viewTransitionMaxMb` in bytes: the limit for textures A plus B (default 64 MiB).
    std::uint64_t max_texture_bytes = 64ull * 1024ull * 1024ull;
    std::uint32_t bytes_per_pixel = 4;
    // `viewTransitionMaxSharedElements`: named groups admitted per transition; 0 disables sharing.
    std::uint32_t max_shared_elements = 8;
};

// Bytes for textures A plus B at the window's pixel size.
std::uint64_t view_transition_texture_bytes(const ViewTransitionEnvironment& env);

} // namespace tessera::ui::animation
