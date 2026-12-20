// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/scene/node_scroll_fx.hpp"
#include "tessera/ui/scene/scroll_physics.hpp"

#include <cstddef>
#include <span>

// Overscroll and fling of a scroll container (docs/specs/interaction-defaults-v1.md sections 7.1
// and 7.3, animation-v1.md section 7). The scroll offset stays clamped; overscroll is a separate
// visual state (`ScrollMotion::stretch`) that the paint pass applies to the content, and a fling is
// a velocity the frame loop integrates. Everything is deterministic: the caller passes `dt`.
namespace tessera::ui {

// The normative profile of animation-v1 section 7.
inline constexpr float kOverscrollMaxRatio = 0.12f; // of the viewport, per axis
inline constexpr float kOverscrollMaxPx = 64.0f;    // hard cap
inline constexpr float kOverscrollStiffness = 220.0f;
inline constexpr float kOverscrollDamping = 26.0f;
inline constexpr float kOverscrollRestPx = 0.5f; // the spring stops below these two
inline constexpr float kOverscrollRestSpeed = 5.0f;
inline constexpr float kPadReleaseSeconds =
    0.09f; // a trackpad that stops sending releases the edge

// Fling (section 7.3).
inline constexpr float kFlingWindowSeconds = 0.1f;   // samples used for the release velocity
inline constexpr float kFlingStaleSeconds = 0.08f;   // a newest sample older than this: no fling
inline constexpr float kFlingMaxSpeed = 8000.0f;     // px/s
inline constexpr float kFlingMinSpeed = 20.0f;       // below this the fling stops
inline constexpr float kFlingDecayPerMs = 0.998f;    // v *= 0.998 ^ dt_ms
inline constexpr float kFlingEdgeShare = 0.2f;       // handed to the spring at an edge ...
inline constexpr float kFlingEdgeMaxSpeed = 1500.0f; // ... but never more than this

// The most the content may be pulled past an edge on an axis whose viewport is `viewport` px.
// The no-profile overload uses the neutral Default profile (the tabulated baseline constants).
[[nodiscard]] float overscroll_limit(float viewport);
[[nodiscard]] float overscroll_limit(float viewport, const ScrollPhysicsProfile& profile);

// True when `node` may stretch past an edge for a continuous input: `overscroll-behavior: auto`
// and an effect of `stretch`, `bounce`, `glow` or the `platform` request (which Tessera resolves
// to stretch). `none` never animates past the edge, and a notched wheel never asks.
[[nodiscard]] bool overscroll_allowed(const Node& node);
[[nodiscard]] bool overscroll_allowed(const Node& node, const ScrollPhysicsProfile& profile);

// A continuous scroll of `node` by (dx, dy) content px (positive moves toward the end). The delta
// first unwinds a stretch it opposes, then moves the offset, and what is left past an edge becomes
// stretch through the resistance curve when `allow_pull` and the node allows it. `hold` is true
// while a pointer keeps pulling (the spring waits for the release), false for a wheel (the spring
// waits `kPadReleaseSeconds` after the last delta). Returns the part nothing consumed; callers
// (wheel and pointer pan) pass that remainder to the next scroll ancestor while `allow_chain`
// holds, with `allow_pull` only on the last eligible container (issue #1861).
struct ScrollRemainder {
    float dx = 0.0f;
    float dy = 0.0f;
};
ScrollRemainder scroll_continuous(Node& node, float dx, float dy, bool hold, bool allow_pull = true,
                                  const ScrollPhysicsProfile* profile = nullptr);

// The wheel's continuous path: 1:1 deltas through the chain of containers (apply_wheel_scroll's
// rule), the last container taking the stretch. Returns true when an offset or a stretch moved.
bool apply_wheel_scroll_continuous(Node& target, float wheel_x, float wheel_y,
                                   const ScrollPhysicsProfile* profile = nullptr);

// A pointer holding the edge let go: the spring starts now, with `vx`/`vy` px/s of visual velocity.
void release_overscroll(Node& node, float vx = 0.0f, float vy = 0.0f);

// Starts a fling at `vx`/`vy` px/s of content velocity (clamped to kFlingMaxSpeed; an axis below
// kFlingMinSpeed is dropped). Cancels a pending smooth scroll. Returns true when something started.
// Stepping the fling follows the nested scroll chain (issue #1861): an edge whose
// `overscroll-behavior` is `auto` hands the remaining delta and velocity to the next scroll
// ancestor, `contain`/`none` stop it, and only the last eligible container springs the edge.
bool start_fling(Node& node, float vx, float vy, const ScrollPhysicsProfile* profile = nullptr);
// Ends a fling without moving the offset (a new pointer down). A stretch keeps springing back.
void stop_fling(Node& node);
[[nodiscard]] bool flinging(const Node& node);
// A press at `target`: ends the fling of every scroll container on its ancestor chain.
void stop_fling_chain(Node& target);

// One timestamped pointer position of a drag, for the release velocity.
struct PanSample {
    double t = 0.0; // seconds
    float x = 0.0f;
    float y = 0.0f;
};
struct PanVelocity {
    float x = 0.0f;
    float y = 0.0f;
};
// Pointer velocity at `release_t` from `samples` (oldest first): those within kFlingWindowSeconds
// of the newest, zero when the newest is older than kFlingStaleSeconds at the release or fewer than
// two remain. The caller negates it for the content (content follows the pointer).
[[nodiscard]] PanVelocity pan_release_velocity(std::span<const PanSample> samples,
                                               double release_t);

// Steps the fling and the spring of one node by `dt` seconds, using `profile` (null keeps the
// neutral Default profile). Returns true while the node still moves, waits to release or hands
// momentum to an outer scroll ancestor. Reduced motion turns edge bounce off and shortens the
// fling with the profile's `reduced_motion_fling_decay_per_ms`.
bool advance_scroll_motion(Node& node, double dt, bool reduced_motion = false,
                           const ScrollPhysicsProfile* profile = nullptr);
// The same for every scroll container of the subtree; returns how many are still active.
std::size_t advance_scroll_motions(Node& root, double dt, bool reduced_motion = false,
                                   const ScrollPhysicsProfile* profile = nullptr);
// The same for the given nodes only (the scroll containers among them).
std::size_t advance_scroll_motions(std::span<Node* const> nodes, double dt,
                                   bool reduced_motion = false,
                                   const ScrollPhysicsProfile* profile = nullptr);

} // namespace tessera::ui
