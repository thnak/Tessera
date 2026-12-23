// SPDX-License-Identifier: MIT

#include "layout_motion_internal.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/ui/frame/layout_motion.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string>

namespace tessera::ui::frame {
namespace {

std::string translate_text(float x, float y) {
    char buffer[2][32] = {};
    const std::to_chars_result first = std::to_chars(buffer[0], buffer[0] + 31, x);
    const std::to_chars_result second = std::to_chars(buffer[1], buffer[1] + 31, y);
    std::string text = "translate(";
    text.append(buffer[0], first.ptr);
    text += "px, ";
    text.append(buffer[1], second.ptr);
    text += "px)";
    return text;
}

style::KeyframeBlock flip_keyframes(float from_x, float from_y) {
    // Offsets are percentages. Anonymous (empty name) on purpose: the style bridge reconciles
    // named animations against the node's `animation-name` list and would stop a named entry it
    // did not start.
    style::KeyframeBlock block;
    block.steps.push_back(style::KeyframeStep{
        0.0, {style::Declaration{"transform", translate_text(from_x, from_y), false, 0}}});
    block.steps.push_back(style::KeyframeStep{
        100.0, {style::Declaration{"transform", translate_text(0.0f, 0.0f), false, 0}}});
    return block;
}

// The offset a running move shows now, relative to the layout position it was started for.
bool shown_offset(const animation::AnimationRuntime& runtime, animation::AnimationId id,
                  float from_x, float from_y, float& x, float& y) {
    x = 0.0f;
    y = 0.0f;
    if (id == 0) {
        return false;
    }
    for (const animation::AnimationEntry& entry : runtime.entries()) {
        if (entry.id != id) {
            continue;
        }
        const double duration = entry.timing.duration;
        const double t = duration > 0.0 ? std::clamp(entry.elapsed / duration, 0.0, 1.0) : 1.0;
        const float remaining = 1.0f - animation::ease(entry.timing.easing, static_cast<float>(t));
        x = from_x * remaining;
        y = from_y * remaining;
        return true;
    }
    return false;
}

constexpr std::string_view kAllowDiscrete = "allow-discrete";

} // namespace

struct LayoutMotion::Walk {
    LayoutMotion& self;
    paint::StyleProvider& styles;
    animation::AnimationRuntime& runtime;
    bool animate;
    bool size_animate;
    Result result;

    // A node whose natural size changed or whose tween is running: the reflow around and inside it
    // already moves what a position slide would, so those slides would play twice.
    bool in_size_motion(const Node& node) const {
        if (!size_animate) {
            return false; // low power drops size: a resized node still slides by its origin
        }
        const auto found = self.entries_.find(node.id());
        if (found == self.entries_.end() || !found->second.has_size) {
            return false;
        }
        const Entry& entry = found->second;
        return entry.tweening || std::abs(node.bounds().width - entry.w) > kThresholdPx ||
               std::abs(node.bounds().height - entry.h) > kThresholdPx;
    }

    bool children_in_size_motion(const Node& node) const {
        for (const auto& child : node.live_children()) {
            if (child->rendered() && !child->presence_exiting() && in_size_motion(*child)) {
                return true;
            }
        }
        return false;
    }

    void visit(Node& node, bool suppress) {
        if (!node.rendered()) {
            return;
        }
        const bool self_motion = self.size_enabled_ && in_size_motion(node);
        if (!node.presence_exiting()) {
            const detail::MotionModes modes = detail::motion_modes_of(styles.resolve(node));
            if (modes.position || modes.size) {
                ++result.tracked;
                const auto [slot, inserted] = self.entries_.try_emplace(node.id());
                Entry& entry = slot->second;
                entry.stamp = self.generation_;
                if (modes.size) {
                    track_size(node, entry);
                } else {
                    end_size(entry);
                }
                if (modes.position) {
                    track_position(node, entry, inserted, suppress || self_motion);
                }
            }
        }
        const bool children_suppress =
            suppress || self_motion || (self.size_enabled_ && children_in_size_motion(node));
        for (const auto& child : node.live_children()) {
            visit(*child, children_suppress);
        }
    }

    void end_size(Entry& entry) {
        if (entry.tweening) {
            self.end_tween(entry);
        }
        entry.has_size = false;
    }

    void track_size(Node& node, Entry& entry) {
        const float w = node.bounds().width;
        const float h = node.bounds().height;
        if (!entry.has_size) {
            // The first sighting is the baseline, never a change.
            entry.has_size = true;
            entry.w = w;
            entry.h = h;
            return;
        }
        const float old_w = entry.w;
        const float old_h = entry.h;
        entry.w = w;
        entry.h = h;
        if (!size_animate) {
            if (entry.tweening) {
                self.end_tween(entry);
            }
            return;
        }
        const bool changed =
            std::abs(old_w - w) > kThresholdPx || std::abs(old_h - h) > kThresholdPx;
        if (!changed) {
            return;
        }
        // A CSS animation or transition of the node's own size is the author's motion; the
        // tween would play on top of it.
        if (self.animation_owns_size(runtime, node.id())) {
            if (entry.tweening) {
                self.end_tween(entry);
            }
            return;
        }
        // Where the node is drawn right now: the running tween's size, else the last layout's.
        const float shown_w = entry.tweening ? entry.cur_w : old_w;
        const float shown_h = entry.tweening ? entry.cur_h : old_h;
        if (entry.tweening) {
            self.end_tween(entry);
        }
        if (std::abs(shown_w - w) <= kThresholdPx && std::abs(shown_h - h) <= kThresholdPx) {
            return;
        }
        entry.to_w = w;
        entry.to_h = h;
        if (self.begin_tween(entry, node, shown_w, shown_h)) {
            ++result.size_started;
        }
    }

    void track_position(Node& node, Entry& entry, bool inserted, bool suppress) {
        const float x = node.bounds().x;
        const float y = node.bounds().y;
        if (inserted || !animate || suppress) {
            // The first sighting is the baseline, never a move; a snap lands the layout at once. A
            // node in a resizing subtree is moved by the reflow, so it only records.
            if (!animate && entry.animation != 0) {
                (void)runtime.stop(entry.animation);
                entry.animation = 0;
                self.stopped_.push_back(node.id());
            }
            entry.x = x;
            entry.y = y;
            return;
        }
        const float moved_x = entry.x - x;
        const float moved_y = entry.y - y;
        const bool moved = std::abs(moved_x) > kThresholdPx || std::abs(moved_y) > kThresholdPx;
        const float old_x = entry.x;
        const float old_y = entry.y;
        entry.x = x;
        entry.y = y;
        // A node with its own transform would lose it under the paint override while it moves, and
        // its box is not what the eye follows; it lands at once.
        if (!moved || node.has_transform()) {
            return;
        }
        // Where the node is drawn right now, relative to the new layout position: the old layout
        // position plus whatever offset the interrupted move still shows.
        float shown_x = 0.0f;
        float shown_y = 0.0f;
        (void)shown_offset(runtime, entry.animation, entry.from_x, entry.from_y, shown_x, shown_y);
        if (entry.animation != 0) {
            (void)runtime.stop(entry.animation);
            entry.animation = 0;
        }
        const float from_x = old_x + shown_x - x;
        const float from_y = old_y + shown_y - y;
        if (std::abs(from_x) <= kThresholdPx && std::abs(from_y) <= kThresholdPx) {
            return;
        }
        animation::AnimationInput input;
        input.target = node.id();
        input.keyframes = flip_keyframes(from_x, from_y);
        input.timing.duration = kDurationSeconds;
        input.timing.easing = self.easing_;
        input.property = "layout-animation";
        entry.animation = runtime.start(std::move(input));
        entry.from_x = from_x;
        entry.from_y = from_y;
        ++result.started;
    }
};

LayoutMotion::LayoutMotion()
    : easing_(animation::Easing{animation::EasingKind::CubicBezier, 0.0f, 0.0f, 0.58f, 1.0f}) {}

void LayoutMotion::bind(const style::CompiledStyleSheet& sheet) {
    if (bound_ == &sheet && bound_rules_ == sheet.rules().size()) {
        return;
    }
    bound_ = &sheet;
    bound_rules_ = sheet.rules().size();
    enabled_ = false;
    size_enabled_ = false;
    discrete_ = false;
    for (const style::CompiledRule& rule : sheet.rules()) {
        for (const style::Declaration& declaration : rule.declarations) {
            const style::PropertyId id = style::property_id(declaration.property);
            discrete_ = discrete_ || ((id == style::PropertyId::Transition ||
                                       id == style::PropertyId::TransitionBehavior) &&
                                      declaration.value.find(kAllowDiscrete) != std::string::npos);
            if (id == style::PropertyId::LayoutAnimation) {
                enabled_ = true;
                if (style::keyword_equals(declaration.value, "size") ||
                    style::keyword_equals(declaration.value, "all")) {
                    size_enabled_ = true;
                }
            }
        }
    }
}

LayoutMotion::Result LayoutMotion::observe(Node& root, paint::StyleProvider& styles,
                                           animation::AnimationRuntime& runtime, bool animate,
                                           bool size_animate) {
    if (!enabled_) {
        entries_.clear();
        charges_.clear();
        size_active_ = 0;
        snap_ = false;
        return {};
    }
    const bool play = animate && !snap_;
    snap_ = false;
    stopped_.clear();
    ++generation_;
    Walk walk{*this, styles, runtime, play, play && size_animate && budget_ != 0, {}};
    walk.visit(root, false);
    // A node that left the tree, stopped being rendered or dropped the property is no longer
    // followed; a move still running for it ends with it.
    std::erase_if(entries_, [&](auto& item) {
        if (item.second.stamp == generation_) {
            return false;
        }
        if (item.second.animation != 0) {
            (void)runtime.stop(item.second.animation);
        }
        if (item.second.tweening) {
            end_tween(item.second);
        }
        return true;
    });
    return walk.result;
}

} // namespace tessera::ui::frame
