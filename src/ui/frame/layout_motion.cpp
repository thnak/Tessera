// SPDX-License-Identifier: MIT

#include "tessera/ui/frame/layout_motion.hpp"

#include "tessera/ui/style/property_id.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string>

namespace tessera::ui::frame {
namespace {

struct Modes {
    bool position = false;
};

Modes modes_of(const style::ComputedStyle& style) {
    const style::StyleValue value = style.find(style::PropertyId::LayoutAnimation);
    Modes modes;
    if (value && (*value == "position" || *value == "all")) {
        modes.position = true;
    }
    return modes;
}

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

} // namespace

struct LayoutMotion::Walk {
    LayoutMotion& self;
    paint::StyleProvider& styles;
    animation::AnimationRuntime& runtime;
    bool animate;
    Result result;

    void visit(Node& node) {
        if (!node.rendered()) {
            return;
        }
        if (modes_of(styles.resolve(node)).position && !node.presence_exiting()) {
            track(node);
        }
        for (const auto& child : node.live_children()) {
            visit(*child);
        }
    }

    void track(Node& node) {
        ++result.tracked;
        const auto [slot, inserted] = self.entries_.try_emplace(node.id());
        Entry& entry = slot->second;
        entry.stamp = self.generation_;
        const float x = node.bounds().x;
        const float y = node.bounds().y;
        if (inserted || !animate) {
            // The first sighting is the baseline, never a move; a snap lands the layout at once.
            if (entry.animation != 0) {
                (void)runtime.stop(entry.animation);
                entry.animation = 0;
            }
            entry.x = x;
            entry.y = y;
            return;
        }
        const float moved_x = entry.x - x;
        const float moved_y = entry.y - y;
        const bool moved =
            std::abs(moved_x) > kThresholdPx || std::abs(moved_y) > kThresholdPx;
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

LayoutMotion::LayoutMotion() : easing_(animation::parse_easing("ease-out").easing) {}

void LayoutMotion::bind(const style::CompiledStyleSheet& sheet) {
    if (bound_ == &sheet && bound_rules_ == sheet.rules().size()) {
        return;
    }
    bound_ = &sheet;
    bound_rules_ = sheet.rules().size();
    enabled_ = false;
    for (const style::CompiledRule& rule : sheet.rules()) {
        for (const style::Declaration& declaration : rule.declarations) {
            if (declaration.property == "layout-animation") {
                enabled_ = true;
                return;
            }
        }
    }
}

LayoutMotion::Result LayoutMotion::observe(Node& root, paint::StyleProvider& styles,
                                           animation::AnimationRuntime& runtime, bool animate) {
    if (!enabled_) {
        entries_.clear();
        snap_ = false;
        return {};
    }
    const bool play = animate && !snap_;
    snap_ = false;
    ++generation_;
    Walk walk{*this, styles, runtime, play, {}};
    walk.visit(root);
    // A node that left the tree, stopped being rendered or dropped the property is no longer
    // followed; a move still running for it ends with it.
    std::erase_if(entries_, [&](const auto& item) {
        if (item.second.stamp == generation_) {
            return false;
        }
        if (item.second.animation != 0) {
            (void)runtime.stop(item.second.animation);
        }
        return true;
    });
    return walk.result;
}

} // namespace tessera::ui::frame
