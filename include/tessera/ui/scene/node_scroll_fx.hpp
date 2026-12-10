// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/detail/cache_line.hpp"

#include <cstdint>

// The on-demand scroll *effects* slot of one scene node: how its overlay scrollbar looks
// (`scrollbar-width`, `scrollbar-color`, the inline direction) and, for the motion slices of
// docs/specs/interaction-defaults-v1.md section 7, the state that only a moving scroller has. A
// plain container that never styles its scrollbar and never overscrolls stores none of it
// (`Node::write_slot` answers a default write from a scratch copy), so the cost is one cache line
// on the nodes that use it and none elsewhere.
namespace tessera::ui {

// `scrollbar-width`: `auto` is the 8 px overlay thumb, `thin` a 4 px one, `none` draws no thumb and
// leaves no hit target (the container still scrolls by wheel, keys and touch).
enum class ScrollbarWidth : std::uint8_t { Auto, Thin, None };

// The resolved scrollbar appearance. A colour is straight RGBA in [0, 1]; `has_thumb` false means
// the engine's neutral grey. `track` is the second colour of `scrollbar-color`: painted behind the
// thumb when present (CSS scrollbar-color, "thumb track").
struct ScrollbarLook {
    float thumb[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float track[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ScrollbarWidth width = ScrollbarWidth::Auto;
    bool has_thumb = false;
    bool has_track = false;
    bool rtl = false; // the vertical thumb sits on the left edge, the inline end of an RTL box

    [[nodiscard]] friend bool operator==(const ScrollbarLook&, const ScrollbarLook&) = default;
};

// The state of a scroller that is overscrolled or flung (interaction-defaults-v1 sections 7.1 and
// 7.3). `stretch` is the visual overscroll in px per axis (positive past the end edge, negative
// past the start edge, 0 at rest), `spring` its velocity, `fling` the content's scroll velocity in
// px/s and `idle` the seconds since a pulling input last moved the edge: negative while a pointer
// holds it (no release yet), otherwise the clock of the trackpad's 90 ms release.
struct ScrollMotion {
    float stretch[2] = {0.0f, 0.0f};
    float spring[2] = {0.0f, 0.0f};
    float fling[2] = {0.0f, 0.0f};
    float idle = 0.0f;

    [[nodiscard]] bool at_rest() const {
        return stretch[0] == 0.0f && stretch[1] == 0.0f && spring[0] == 0.0f && spring[1] == 0.0f &&
               fling[0] == 0.0f && fling[1] == 0.0f;
    }
    [[nodiscard]] friend bool operator==(const ScrollMotion&, const ScrollMotion&) = default;
};

class NodeScrollFx {
public:
    // True when the stored look changed.
    bool set_look(const ScrollbarLook& look) {
        if (look == look_) {
            return false;
        }
        look_ = look;
        return true;
    }
    [[nodiscard]] const ScrollbarLook& look() const {
        return look_;
    }
    // True when the stored motion changed.
    bool set_motion(const ScrollMotion& motion) {
        if (motion == motion_) {
            return false;
        }
        motion_ = motion;
        return true;
    }
    [[nodiscard]] const ScrollMotion& motion() const {
        return motion_;
    }

private:
    ScrollbarLook look_;
    ScrollMotion motion_;
};

static_assert(sizeof(NodeScrollFx) <= 64, "the effects slot is one cache line");

TESSERA_CACHE_LINE_GROUP(NodeScrollFx);

} // namespace tessera::ui
