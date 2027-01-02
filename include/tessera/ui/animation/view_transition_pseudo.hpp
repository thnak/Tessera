// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/view_transition_spec.hpp"

#include <array>
#include <string_view>

namespace tessera::ui::animation {

// The fixed pseudo-element tree drawn while Composing (spec section 5). It is data for the
// compositor: the pseudo-elements are not scene nodes and cannot be selected from app code.
inline constexpr std::array<std::string_view, 5> kViewTransitionPseudoNames = {
    "::view-transition",
    "::view-transition-group(root)",
    "::view-transition-image-pair(root)",
    "::view-transition-old(root)",
    "::view-transition-new(root)",
};

enum class ViewTransitionClipKind : std::uint8_t {
    None,
    Circle,
    Inset,
};

// The paint-only style of ::view-transition-old(root) or ::view-transition-new(root).
struct ViewTransitionImageStyle {
    float opacity = 1.0f;
    float translate_x = 0.0f;
    float translate_y = 0.0f;
    ViewTransitionClipKind clip = ViewTransitionClipKind::None;
    // clip: circle(circle_r at circle_x circle_y), in window px.
    float circle_x = 0.0f;
    float circle_y = 0.0f;
    float circle_r = 0.0f;
    // clip: inset(top right bottom left), in window px.
    float inset_top = 0.0f;
    float inset_right = 0.0f;
    float inset_bottom = 0.0f;
    float inset_left = 0.0f;
    int z_index = 0;
};

// The --vt-* custom properties set on :root while Composing (spec section 5).
struct ViewTransitionVars {
    float x = 0.0f;
    float y = 0.0f;
    float r = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float duration_ms = 0.0f;
    float progress = 0.0f;
    // Unclamped time since the transition started, in ms, for sampling developer `animation*`
    // rules on pseudo-elements (view-transitions-v1 section 5).
    double elapsed_ms = 0.0;
};

struct ViewTransitionPseudoTree {
    bool present = false;
    ViewTransitionVars vars;
    ViewTransitionImageStyle old_image;
    ViewTransitionImageStyle new_image;
};

// A spec with its origin, duration and reduced-motion rules already resolved.
struct ResolvedViewTransition {
    ViewTransitionEffect effect = ViewTransitionEffect::Crossfade;
    WipeDirection wipe_direction = WipeDirection::Right;
    bool reverse = false;
    float origin_x = 0.0f;
    float origin_y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    float duration_ms = 0.0f;
};

// Distance from (x, y) to the farthest window corner: --vt-r.
float view_transition_radius(float x, float y, float width, float height);

// The built-in effect at an eased `progress` in [0, 1]. Pure and deterministic.
ViewTransitionPseudoTree sample_view_transition_tree(const ResolvedViewTransition& resolved,
                                                     float progress);

} // namespace tessera::ui::animation
