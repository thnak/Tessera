// SPDX-License-Identifier: MIT

#include "tessera/ui/behavior/menu_aim.hpp"
#include "tessera/ui/behavior/menu_aim_arbiter.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <limits>
#include <memory>
#include <string_view>

namespace tessera::ui::behavior {
namespace {

// The manifest's option order: `active`, `idleMs`.
constexpr std::string_view kOptionNames[] = {"active", "idleMs"};

bool within(const Node* node, const Node* target) {
    for (; node != nullptr; node = node->parent()) {
        if (node == target) {
            return true;
        }
    }
    return false;
}

} // namespace

void MenuAim::attach(const Targets& targets, const Services& services, const ArgsView& args) {
    if (!targets.all_attached() || targets.nodes.size() < 2 || targets.nodes[0] == nullptr ||
        targets.nodes[1] == nullptr) {
        return;
    }
    anchor_ = targets.nodes[0];
    panel_ = targets.nodes[1];
    router_ = services.router;
    arbiter_ = services.menu_aim;
    arbiter_registered_ = false;
    deadline_ = services.deadline;
    attached_ = true;
    read_options(args);
    reset_tracking();
    recompute(true);
}

void MenuAim::update(const ArgsView& args) {
    if (!attached_) {
        return;
    }
    const bool was_active = active_;
    read_options(args);
    const bool fresh_active = active_ && !was_active;
    if (!active_) {
        reset_tracking();
    }
    recompute(fresh_active);
}

void MenuAim::tick(double now_s) {
    if (!attached_) {
        return;
    }
    if (idle_tracking_ && !idle_reached_) {
        const double threshold_s = idle_ms_ / 1000.0;
        if (std::isfinite(now_s) && now_s >= idle_since_s_ + threshold_s) {
            idle_reached_ = true;
            request_deadline(std::numeric_limits<double>::infinity());
        }
    }
    recompute(false);
}

void MenuAim::detach() {
    if (arbiter_ != nullptr && arbiter_registered_) {
        arbiter_->unregister(this);
    }
    arbiter_registered_ = false;
    request_deadline(std::numeric_limits<double>::infinity());
    anchor_ = nullptr;
    panel_ = nullptr;
    router_ = nullptr;
    arbiter_ = nullptr;
    deadline_ = {};
    attached_ = false;
    active_ = false;
    idle_ms_ = kDefaultIdleMs;
    reset_tracking();
    outputs_ = {};
}

std::span<const OutputValue> MenuAim::outputs() const {
    return outputs_;
}

void MenuAim::read_options(const ArgsView& args) {
    active_ = false;
    idle_ms_ = kDefaultIdleMs;
    if (const ArgValue* active = args.find("active", kOptionNames);
        active != nullptr && active->kind == ArgValue::Kind::Bool) {
        active_ = active->boolean;
    }
    if (const ArgValue* idle_ms = args.find("idleMs", kOptionNames);
        idle_ms != nullptr && idle_ms->kind == ArgValue::Kind::Number &&
        std::isfinite(idle_ms->number) && idle_ms->number >= 0.0) {
        idle_ms_ = idle_ms->number;
    }
}

void MenuAim::reset_tracking() {
    has_apex_ = false;
    apex_ = {};
    apex_sequence_ = 0;
    has_sample_ = false;
    sample_sequence_ = 0;
    sample_ = {};
    sample_timestamp_s_ = 0.0;
    idle_tracking_ = false;
    idle_reached_ = false;
    idle_since_s_ = 0.0;
    tracked_sequence_ = 0;
    request_deadline(std::numeric_limits<double>::infinity());
}

void MenuAim::request_deadline(double at_s) {
    if (at_s == deadline_s_) {
        return;
    }
    deadline_s_ = at_s;
    deadline_.request_deadline(this, at_s);
}

void MenuAim::set_outputs(bool hovered, bool aiming, bool leaving, bool idle, bool blocked) {
    const bool values[kOutputCount] = {hovered, aiming, leaving, idle, blocked};
    for (std::size_t i = 0; i < kOutputCount; ++i) {
        outputs_[i].kind = OutputValue::Kind::Bool;
        outputs_[i].boolean = values[i];
    }
}

void MenuAim::recompute(bool fresh_active) {
    bool anchor_hovered = false;
    bool in_panel = false;
    bool aiming = false;
    bool leaving = false;
    bool blocked = false;
    bool idle = false;
    if (attached_ && anchor_ != nullptr && panel_ != nullptr && router_ != nullptr) {
        const PointerSample& sample = router_->pointer_sample();
        const bool pointer_valid = sample.valid;
        const AimPoint point{sample.x, sample.y};
        const bool new_sample =
            pointer_valid && (!has_sample_ || sample.sequence != sample_sequence_);
        if (new_sample) {
            has_sample_ = true;
            sample_sequence_ = sample.sequence;
            sample_ = point;
            sample_timestamp_s_ = sample.timestamp_s;
        }
        const Node* hovered = router_->hovered();
        anchor_hovered = within(hovered, anchor_);
        const rhi::Rect panel_rect = panel_->world_bounds();
        in_panel =
            pointer_valid && (menu_aim_in_rect(point, panel_rect) || within(hovered, panel_));

        if (active_ && fresh_active) {
            // The activation sample is the apex of the initial triangle. A pointer resting on the
            // anchor or panel is inside the aim region; a pointer elsewhere leaves it at once, so
            // a panel opened by a keyboard shortcut does not wait for a pointer move to settle.
            has_apex_ = pointer_valid;
            apex_ = point;
            apex_sequence_ = sample.sequence;
            idle_tracking_ = false;
            idle_reached_ = false;
            tracked_sequence_ = 0;
        }
        if (active_) {
            if (pointer_valid && anchor_hovered) {
                // Moving while still on the anchor keeps the triangle rooted at the latest point on
                // the anchor side; once the pointer leaves the anchor the apex stays fixed so the
                // cone covers the travel to the panel and back.
                has_apex_ = true;
                apex_ = point;
                apex_sequence_ = sample.sequence;
            } else if (pointer_valid && !has_apex_) {
                has_apex_ = true;
                apex_ = point;
                apex_sequence_ = sample.sequence;
            }
            if (!pointer_valid) {
                aiming = false;
                leaving = false;
            } else if (anchor_hovered || in_panel) {
                aiming = true;
                leaving = false;
            } else if (!has_apex_ || (sample.sequence == apex_sequence_ && point.x == apex_.x &&
                                      point.y == apex_.y)) {
                // The activation sample, away from both the anchor and the panel: not aiming yet,
                // and leaving is true only when the panel was activated away from the pointer.
                aiming = false;
                leaving = fresh_active;
            } else {
                const AimTriangle triangle = menu_aim_triangle(apex_, panel_rect);
                aiming = menu_aim_in_triangle(point, triangle);
                leaving = !aiming;
            }
            const bool idle_candidate =
                pointer_valid && has_apex_ && aiming && !anchor_hovered && !in_panel;
            if (idle_candidate) {
                if (!idle_tracking_ || sample.sequence != tracked_sequence_) {
                    idle_tracking_ = true;
                    idle_reached_ = false;
                    idle_since_s_ = sample.timestamp_s;
                    tracked_sequence_ = sample.sequence;
                }
                if (idle_reached_) {
                    idle = true;
                    request_deadline(std::numeric_limits<double>::infinity());
                } else {
                    request_deadline(idle_since_s_ + idle_ms_ / 1000.0);
                }
            } else {
                idle_tracking_ = false;
                idle_reached_ = false;
                request_deadline(std::numeric_limits<double>::infinity());
            }
        } else {
            idle_tracking_ = false;
            idle_reached_ = false;
            request_deadline(std::numeric_limits<double>::infinity());
        }
        // Only an active aim owns a table slot, so a long menu of plain items that all carry the
        // hook (one call site per MenuItem) never fills the fixed table; a closed sibling still
        // reads the active entries, so its `blocked` output needs no slot of its own.
        if (arbiter_ != nullptr) {
            if (active_ && !arbiter_registered_) {
                arbiter_registered_ = arbiter_->register_owner(this, anchor_, panel_);
                if (!arbiter_registered_) {
                    arbiter_ = nullptr; // a full table degrades to standalone, never a crash
                }
            } else if (!active_ && arbiter_registered_) {
                arbiter_->unregister(this);
                arbiter_registered_ = false;
            }
        }
        if (pointer_valid && arbiter_ != nullptr) {
            blocked = arbiter_->blocked(this, anchor_, point);
        }
        if (arbiter_ != nullptr) {
            arbiter_->update(this, active_, active_ && has_apex_, apex_);
        }
    }
    set_outputs(anchor_hovered, aiming, leaving, idle, blocked);
}

std::unique_ptr<Behavior> create_menu_aim() {
    return std::make_unique<MenuAim>();
}

} // namespace tessera::ui::behavior
