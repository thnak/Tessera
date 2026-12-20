// SPDX-License-Identifier: MIT
//
// Overscroll and fling (include/tessera/ui/scene/scroll_motion.hpp). Allocation-free, UI-thread
// only, no wall clock: the frame loop passes `dt`, so one dt sequence always gives one result.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "tessera/ui/scene/scroll_snap.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui {
namespace {

// The resistance curve of animation-v1 section 7: visual = max * raw / (raw + max), monotonic and
// asymptotically `max`. `from_visual` is its inverse, so a held edge can be pulled or unwound by
// raw pointer distance while the stored state stays the visual one the spring animates.
float to_visual(float raw, float limit) {
    return limit * raw / (raw + limit);
}
float from_visual(float visual, float limit) {
    const float capped = std::min(visual, limit * 0.999f);
    return limit * capped / (limit - capped);
}

constexpr float kSpringStep = 1.0f / 120.0f; // fixed sub-step, so a long dt integrates stably

float sign_of(float value) {
    return value < 0.0f ? -1.0f : 1.0f;
}

struct AxisView {
    float viewport;
    float max_offset;
    float offset;
    bool scrollable;
};

AxisView axis_of(const Node& node, int axis) {
    return axis == 0 ? AxisView{scrollport_width(node), max_scroll_x(node), node.scroll_x(),
                                node.scrollable_x()}
                     : AxisView{scrollport_height(node), max_scroll_y(node), node.scroll_y(),
                                node.scrollable_y()};
}

// The next scroll container outward from `node`, or nullptr at the root. Fling momentum follows
// the same chain as wheel and pan deltas: a container that reaches its end hands the rest to its
// nearest scrollable ancestor while its `overscroll-behavior` allows chaining.
Node* next_scroll_container(Node& node) {
    Node* const parent = node.parent();
    return parent == nullptr ? nullptr : scroll_target(*parent);
}

// The first outer container that scrolls `axis`, starting at `next`. A scroll container whose
// `overscroll-behavior` is `contain`/`none` stops the hand-off even when it does not scroll the
// axis, matching the wheel chain.
Node* handoff_target(Node* next, int axis) {
    for (Node* container = next; container != nullptr;) {
        const bool scrolls_axis = axis == 0 ? container->scrollable_x() : container->scrollable_y();
        if (scrolls_axis) {
            return container;
        }
        if (!allow_chain(*container)) {
            return nullptr;
        }
        Node* const parent = container->parent();
        container = parent == nullptr ? nullptr : scroll_target(*parent);
    }
    return nullptr;
}

} // namespace

float overscroll_limit(float viewport) {
    return overscroll_limit(viewport, kDefaultScrollPhysics);
}

float overscroll_limit(float viewport, const ScrollPhysicsProfile& profile) {
    if (!(viewport > 0.0f)) {
        return 0.0f;
    }
    return std::min(viewport * profile.overscroll_max_ratio, profile.overscroll_max_px);
}

bool overscroll_allowed(const Node& node) {
    return overscroll_allowed(node, kDefaultScrollPhysics);
}

bool overscroll_allowed(const Node& node, const ScrollPhysicsProfile& profile) {
    if (!profile.edge_bounce || !animates_overscroll(node)) {
        return false;
    }
    switch (node.overscroll_effect()) {
    case OverscrollEffect::Stretch:
    case OverscrollEffect::Bounce:
    case OverscrollEffect::Glow:
    case OverscrollEffect::Platform:
        return true;
    case OverscrollEffect::None:
        break;
    }
    return false;
}

ScrollRemainder scroll_continuous(Node& node, float dx, float dy, bool hold, bool allow_pull,
                                  const ScrollPhysicsProfile* profile) {
    const ScrollPhysicsProfile& physics = profile != nullptr ? *profile : kDefaultScrollPhysics;
    ScrollMotion motion = node.scroll_motion();
    const ScrollMotion before = motion;
    const bool pull_ok = allow_pull && overscroll_allowed(node, physics);
    float delta[2] = {std::isfinite(dx) ? dx : 0.0f, std::isfinite(dy) ? dy : 0.0f};
    float offset[2] = {node.scroll_x(), node.scroll_y()};
    bool pulled = false;

    for (int axis = 0; axis < 2; ++axis) {
        const AxisView view = axis_of(node, axis);
        if (!view.scrollable || delta[axis] == 0.0f) {
            continue; // an axis this container does not scroll hands its delta on untouched
        }
        const float limit = overscroll_limit(view.viewport, physics);
        float& visual = motion.stretch[axis];
        // 1. A delta against the stretch unwinds it before anything scrolls.
        if (visual != 0.0f && (delta[axis] < 0.0f) != (visual < 0.0f)) {
            float raw = from_visual(std::abs(visual), limit);
            const float used = std::min(raw, std::abs(delta[axis]));
            raw -= used;
            delta[axis] += delta[axis] < 0.0f ? used : -used;
            visual = sign_of(visual) * to_visual(raw, limit);
            motion.spring[axis] = 0.0f;
            pulled = true;
            if (delta[axis] == 0.0f) {
                continue;
            }
        }
        // 2. The offset moves, clamped to its range.
        const float target = std::clamp(view.offset + delta[axis], 0.0f, view.max_offset);
        delta[axis] -= target - view.offset;
        offset[axis] = target;
        // 3. What is left past an edge becomes stretch, through the resistance.
        if (delta[axis] != 0.0f && pull_ok && view.max_offset > 0.0f && limit > 0.0f) {
            const float raw = from_visual(std::abs(visual), limit) + std::abs(delta[axis]);
            visual = sign_of(delta[axis]) * to_visual(raw, limit);
            motion.spring[axis] = 0.0f;
            delta[axis] = 0.0f;
            pulled = true;
        }
    }

    if (offset[0] != node.scroll_x() || offset[1] != node.scroll_y()) {
        (void)scroll_to(node, offset[0], offset[1]);
    }
    if (pulled) {
        motion.idle =
            hold ? -1.0f : 0.0f; // the pointer holds the edge, or the pad's clock restarts
    }
    if (!(motion == before)) {
        node.set_scroll_motion(motion);
    }
    return {delta[0], delta[1]};
}

bool apply_wheel_scroll_continuous(Node& target, float wheel_x, float wheel_y,
                                   const ScrollPhysicsProfile* profile) {
    Node* container = scroll_target(target);
    float dx = (std::isfinite(wheel_x) ? wheel_x : 0.0f) * kPixelsPerWheelUnit;
    float dy = (std::isfinite(wheel_y) ? wheel_y : 0.0f) * kPixelsPerWheelUnit;
    bool changed = false;
    while (container != nullptr) {
        Node* const parent = container->parent();
        Node* const next = parent == nullptr ? nullptr : scroll_target(*parent);
        // Only the last container of the chain stretches (animation-v1 section 7, nested scroll).
        const bool last = !allow_chain(*container) || next == nullptr;
        const ScrollRemainder left = scroll_continuous(*container, dx, dy, false, last, profile);
        changed = changed || left.dx != dx || left.dy != dy;
        dx = left.dx;
        dy = left.dy;
        if (last || (dx == 0.0f && dy == 0.0f)) {
            break;
        }
        container = next;
    }
    return changed;
}

void release_overscroll(Node& node, float vx, float vy) {
    ScrollMotion motion = node.scroll_motion();
    if (motion.stretch[0] == 0.0f && motion.stretch[1] == 0.0f) {
        return;
    }
    motion.idle = 1.0f; // past the trackpad's release threshold: the spring starts now
    motion.spring[0] = motion.stretch[0] != 0.0f && std::isfinite(vx) ? vx : 0.0f;
    motion.spring[1] = motion.stretch[1] != 0.0f && std::isfinite(vy) ? vy : 0.0f;
    node.set_scroll_motion(motion);
}

bool start_fling(Node& node, float vx, float vy, const ScrollPhysicsProfile* profile) {
    const ScrollPhysicsProfile& physics = profile != nullptr ? *profile : kDefaultScrollPhysics;
    ScrollMotion motion = node.scroll_motion();
    const float requested[2] = {vx, vy};
    bool started = false;
    for (int axis = 0; axis < 2; ++axis) {
        float v = std::isfinite(requested[axis]) ? requested[axis] : 0.0f;
        v = std::clamp(v, -physics.fling_max_speed, physics.fling_max_speed);
        if (std::abs(v) < physics.fling_min_speed || !axis_of(node, axis).scrollable) {
            v = 0.0f;
        }
        motion.fling[axis] = v;
        started = started || v != 0.0f;
    }
    if (!started) {
        return false;
    }
    node.clear_scroll_animation(); // a fling replaces an eased move
    node.set_scroll_motion(motion);
    return true;
}

void stop_fling(Node& node) {
    ScrollMotion motion = node.scroll_motion();
    if (motion.fling[0] == 0.0f && motion.fling[1] == 0.0f) {
        return;
    }
    motion.fling[0] = 0.0f;
    motion.fling[1] = 0.0f;
    node.set_scroll_motion(motion);
}

void stop_fling_chain(Node& target) {
    for (Node* node = &target; node != nullptr; node = node->parent()) {
        if (node->scrollable_x() || node->scrollable_y()) {
            stop_fling(*node);
        }
    }
}

bool flinging(const Node& node) {
    const ScrollMotion motion = node.scroll_motion();
    return motion.fling[0] != 0.0f || motion.fling[1] != 0.0f;
}

PanVelocity pan_release_velocity(std::span<const PanSample> samples, double release_t) {
    if (samples.size() < 2) {
        return {};
    }
    const PanSample& newest = samples.back();
    if (release_t - newest.t > static_cast<double>(kFlingStaleSeconds)) {
        return {};
    }
    std::size_t first = samples.size() - 1;
    while (first > 0 &&
           newest.t - samples[first - 1].t <= static_cast<double>(kFlingWindowSeconds)) {
        --first;
    }
    const PanSample& oldest = samples[first];
    const double span = newest.t - oldest.t;
    if (first == samples.size() - 1 || span < 0.001) {
        return {};
    }
    return {static_cast<float>((newest.x - oldest.x) / span),
            static_cast<float>((newest.y - oldest.y) / span)};
}

namespace {

// One pending momentum hand-off to an outer container: the overshoot of this step on an axis and
// the velocity that continues it. Both axes reaching the same container are coalesced so it emits
// one Scroll event and takes one motion update.
struct PendingHandoff {
    Node* target = nullptr;
    float dx = 0.0f;
    float dy = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
};

// Integrates the fling of one node; returns whether any axis is still flying or momentum was
// handed off (the frame loop must keep ticking for the receiving ancestor).
bool step_fling(Node& node, ScrollMotion& motion, double dt, const ScrollPhysicsProfile& physics) {
    const float decay =
        static_cast<float>(std::pow(static_cast<double>(physics.fling_decay_per_ms), dt * 1000.0));
    float offset[2] = {node.scroll_x(), node.scroll_y()};
    bool flying = false;
    PendingHandoff pending[2];
    std::size_t pending_count = 0;
    for (int axis = 0; axis < 2; ++axis) {
        float& v = motion.fling[axis];
        if (v == 0.0f) {
            continue;
        }
        v *= decay;
        if (std::abs(v) < physics.fling_min_speed) {
            v = 0.0f;
            continue;
        }
        const AxisView view = axis_of(node, axis);
        const float desired = offset[axis] + v * static_cast<float>(dt);
        const float landed = std::clamp(desired, 0.0f, view.max_offset);
        offset[axis] = landed;
        if (landed != desired) {
            // An edge: hand over to the next scroll ancestor while this container's
            // `overscroll-behavior` allows it; only the final container of the chain stretches.
            Node* const next = next_scroll_container(node);
            Node* const target =
                allow_chain(node) && next != nullptr ? handoff_target(next, axis) : nullptr;
            if (target != nullptr) {
                std::size_t slot = 0;
                while (slot < pending_count && pending[slot].target != target) {
                    ++slot;
                }
                if (slot == pending_count) {
                    pending[pending_count++] = PendingHandoff{target, 0.0f, 0.0f, 0.0f, 0.0f};
                }
                if (axis == 0) {
                    pending[slot].dx = desired - landed;
                    pending[slot].vx = v;
                } else {
                    pending[slot].dy = desired - landed;
                    pending[slot].vy = v;
                }
            } else if (allow_chain(node) && next == nullptr && overscroll_allowed(node, physics) &&
                       view.max_offset > 0.0f) {
                // The last eligible container of the chain keeps the spring hand-off.
                motion.spring[axis] = sign_of(v) * std::min(physics.fling_edge_share * std::abs(v),
                                                            physics.fling_edge_max_speed);
                motion.idle = 1.0f;
            }
            v = 0.0f;
            continue;
        }
        flying = true;
    }
    if (offset[0] != node.scroll_x() || offset[1] != node.scroll_y()) {
        (void)scroll_to(node, offset[0], offset[1]);
    }
    for (std::size_t i = 0; i < pending_count; ++i) {
        const PendingHandoff& hand = pending[i];
        if (hand.dx != 0.0f || hand.dy != 0.0f) {
            (void)scroll_to(*hand.target, hand.target->scroll_x() + hand.dx,
                            hand.target->scroll_y() + hand.dy);
        }
        ScrollMotion outer = hand.target->scroll_motion();
        bool seeded = false;
        if (hand.vx != 0.0f && hand.target->scrollable_x()) {
            outer.fling[0] = std::clamp(outer.fling[0] + hand.vx, -physics.fling_max_speed,
                                        physics.fling_max_speed);
            seeded = true;
        }
        if (hand.vy != 0.0f && hand.target->scrollable_y()) {
            outer.fling[1] = std::clamp(outer.fling[1] + hand.vy, -physics.fling_max_speed,
                                        physics.fling_max_speed);
            seeded = true;
        }
        if (seeded) {
            hand.target->clear_scroll_animation();
            hand.target->set_scroll_motion(outer);
        }
    }
    return flying || pending_count > 0;
}

// The spring of one node, started once the pointer let go or the pad went quiet.
bool step_spring(Node& node, ScrollMotion& motion, double dt, const ScrollPhysicsProfile& physics) {
    if (motion.stretch[0] == 0.0f && motion.stretch[1] == 0.0f && motion.spring[0] == 0.0f &&
        motion.spring[1] == 0.0f) {
        return false;
    }
    if (motion.idle < 0.0f) {
        return true; // a pointer still holds the edge
    }
    motion.idle += static_cast<float>(dt);
    if (motion.idle < kPadReleaseSeconds) {
        return true; // the pad may still send deltas
    }
    bool moving = false;
    for (int axis = 0; axis < 2; ++axis) {
        float& x = motion.stretch[axis];
        float& v = motion.spring[axis];
        if (x == 0.0f && v == 0.0f) {
            continue;
        }
        const float limit =
            overscroll_limit(axis == 0 ? scrollport_width(node) : scrollport_height(node), physics);
        double remaining = dt;
        while (remaining > 0.0) {
            const float h =
                static_cast<float>(std::min(remaining, static_cast<double>(kSpringStep)));
            const float a = -physics.overscroll_stiffness * x - physics.overscroll_damping * v;
            v += a * h;
            x += v * h;
            remaining -= static_cast<double>(h);
        }
        x = std::clamp(x, -limit, limit);
        if (std::abs(x) < kOverscrollRestPx && std::abs(v) < kOverscrollRestSpeed) {
            x = 0.0f;
            v = 0.0f;
        } else {
            moving = true;
        }
    }
    return moving;
}

} // namespace

bool advance_scroll_motion(Node& node, double dt, bool reduced_motion,
                           const ScrollPhysicsProfile* profile) {
    const ScrollPhysicsProfile& physics = profile != nullptr ? *profile : kDefaultScrollPhysics;
    ScrollMotion motion = node.scroll_motion();
    if (motion.at_rest()) {
        return false;
    }
    if (reduced_motion) {
        // Edge bounce is off under reduced motion; a fling still moves, with the stronger decay
        // from the profile so its travel is shortened deterministically.
        const bool was_flying = motion.fling[0] != 0.0f || motion.fling[1] != 0.0f;
        motion.stretch[0] = 0.0f;
        motion.stretch[1] = 0.0f;
        motion.spring[0] = 0.0f;
        motion.spring[1] = 0.0f;
        ScrollPhysicsProfile shortened = physics;
        shortened.fling_decay_per_ms = physics.reduced_motion_fling_decay_per_ms;
        shortened.edge_bounce = false;
        if (!was_flying) {
            node.set_scroll_motion(motion);
            return false;
        }
        if (!std::isfinite(dt) || dt <= 0.0) {
            node.set_scroll_motion(motion);
            return true;
        }
        const bool active = step_fling(node, motion, dt, shortened);
        node.set_scroll_motion(motion);
        if (!active) {
            (void)scroll_snap::settle(node);
        }
        return active;
    }
    if (!std::isfinite(dt) || dt <= 0.0) {
        return true;
    }
    bool active = false;
    const bool was_flying = motion.fling[0] != 0.0f || motion.fling[1] != 0.0f;
    if (was_flying) {
        active = step_fling(node, motion, dt, physics);
    }
    active = step_spring(node, motion, dt, physics) || active;
    node.set_scroll_motion(motion);
    if (was_flying && !active) {
        (void)scroll_snap::settle(node); // the fling came to rest: settle on a snap position
    }
    return active;
}

std::size_t advance_scroll_motions(std::span<Node* const> nodes, double dt, bool reduced_motion,
                                   const ScrollPhysicsProfile* profile) {
    std::size_t active = 0;
    for (Node* node : nodes) {
        if (node->scrollable_x() || node->scrollable_y()) {
            active += advance_scroll_motion(*node, dt, reduced_motion, profile) ? 1 : 0;
        }
    }
    return active;
}

std::size_t advance_scroll_motions(Node& root, double dt, bool reduced_motion,
                                   const ScrollPhysicsProfile* profile) {
    std::size_t active = 0;
    if (root.scrollable_x() || root.scrollable_y()) {
        active += advance_scroll_motion(root, dt, reduced_motion, profile) ? 1 : 0;
    }
    for (const auto& child : root.children()) {
        active += advance_scroll_motions(*child, dt, reduced_motion, profile);
    }
    return active;
}

} // namespace tessera::ui
