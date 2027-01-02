// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/view_transition_pseudo.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::animation {

float view_transition_token_ms(ViewTransitionDurationToken token) {
    switch (token) {
    case ViewTransitionDurationToken::Fast:
        return 120.0f;
    case ViewTransitionDurationToken::Normal:
        return 200.0f;
    case ViewTransitionDurationToken::Slow:
        return 320.0f;
    }
    return 320.0f;
}

std::string_view view_transition_skip_reason_name(ViewTransitionSkipReason reason) {
    switch (reason) {
    case ViewTransitionSkipReason::None:
        return "none";
    case ViewTransitionSkipReason::ReducedMotion:
        return "reducedMotion";
    case ViewTransitionSkipReason::LowPower:
        return "lowPower";
    case ViewTransitionSkipReason::Resize:
        return "resize";
    case ViewTransitionSkipReason::Budget:
        return "budget";
    case ViewTransitionSkipReason::Hidden:
        return "hidden";
    case ViewTransitionSkipReason::Error:
        return "error";
    case ViewTransitionSkipReason::Interrupted:
        return "interrupted";
    case ViewTransitionSkipReason::UserSkip:
        return "userSkip";
    case ViewTransitionSkipReason::Capture:
        return "capture";
    }
    return "none";
}

std::uint64_t view_transition_texture_bytes(const ViewTransitionEnvironment& env) {
    const auto px_w =
        static_cast<std::uint64_t>(std::llround(std::max(0.0f, env.width * env.dpi_scale)));
    const auto px_h =
        static_cast<std::uint64_t>(std::llround(std::max(0.0f, env.height * env.dpi_scale)));
    return 2ull * px_w * px_h * env.bytes_per_pixel;
}

float view_transition_radius(float x, float y, float width, float height) {
    const float dx = std::max(x, width - x);
    const float dy = std::max(y, height - y);
    return std::sqrt(dx * dx + dy * dy);
}

ViewTransitionPseudoTree sample_view_transition_tree(const ResolvedViewTransition& resolved,
                                                     float progress) {
    const float p = std::clamp(progress, 0.0f, 1.0f);
    const float radius = view_transition_radius(resolved.origin_x, resolved.origin_y,
                                                resolved.width, resolved.height);
    ViewTransitionPseudoTree tree;
    tree.present = true;
    tree.vars = {resolved.origin_x, resolved.origin_y,    radius, resolved.width,
                 resolved.height,   resolved.duration_ms, p};
    tree.old_image.z_index = 1;
    tree.new_image.z_index = 2;
    const float rest = 1.0f - p;
    switch (resolved.effect) {
    case ViewTransitionEffect::Crossfade:
        tree.old_image.opacity = rest;
        tree.new_image.opacity = p;
        break;
    case ViewTransitionEffect::CircleReveal:
        tree.new_image.clip = ViewTransitionClipKind::Circle;
        tree.new_image.circle_x = resolved.origin_x;
        tree.new_image.circle_y = resolved.origin_y;
        tree.new_image.circle_r = radius * p;
        break;
    case ViewTransitionEffect::Wipe:
        // The direction is where the moving edge travels: Left reveals from the right edge.
        tree.new_image.clip = ViewTransitionClipKind::Inset;
        switch (resolved.wipe_direction) {
        case WipeDirection::Left:
            tree.new_image.inset_left = rest * resolved.width;
            break;
        case WipeDirection::Right:
            tree.new_image.inset_right = rest * resolved.width;
            break;
        case WipeDirection::Up:
            tree.new_image.inset_top = rest * resolved.height;
            break;
        case WipeDirection::Down:
            tree.new_image.inset_bottom = rest * resolved.height;
            break;
        }
        break;
    case ViewTransitionEffect::Slide: {
        const float width = resolved.reverse ? -resolved.width : resolved.width;
        tree.old_image.translate_x = -p * width;
        tree.new_image.translate_x = rest * width;
        break;
    }
    }
    return tree;
}

} // namespace tessera::ui::animation
