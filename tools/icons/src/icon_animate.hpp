// SPDX-License-Identifier: MIT
//
// Animated Iconify icons (SVG SMIL) -> `Path` nodes and CSS `@keyframes`, at build time
// (docs/specs/components/AnimatedIcon.md). The supported subset is what a `Path` can animate from
// CSS: `stroke-dashoffset`, `stroke-dasharray`, `opacity`, `fill`, `stroke`, path `d` between
// shapes of the same commands, and `animateTransform` rotate/translate/scale, with `begin` offsets
// (and
// `<id>.end`), `repeatCount`, `keyTimes`, `keySplines` and linear, spline or discrete `calcMode`.
// Anything else is refused with a reason and the icon is drawn as its static shapes.

#pragma once

#include "icon_types.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::icons {

// One icon as the converter reads it.
struct AnimatedSource {
    std::string name; // "prefix:name"
    std::string body; // the Iconify body
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

struct AnimatedOutput {
    std::string tsx; // AnimatedIconGlyph.tsx
    std::string css; // animated-icons.css
    // "TESSERA_ICON_ANIMATION_UNSUPPORTED: prefix:name: reason", one per icon drawn static.
    std::vector<std::string> diagnostics;
};

// Whether a body holds SMIL animation elements.
[[nodiscard]] bool has_animation(std::string_view body);

// The body with every animation element removed: its static first frame.
[[nodiscard]] std::string strip_animation(std::string_view body);

// Converts every source. Fails only for a body whose shapes cannot be read at all.
[[nodiscard]] std::expected<AnimatedOutput, std::string>
build_animated_icons(const std::vector<AnimatedSource>& sources);

} // namespace tessera::icons
