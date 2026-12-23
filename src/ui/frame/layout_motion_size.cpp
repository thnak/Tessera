// SPDX-License-Identifier: MIT
//
// The size half of layout motion (element-transitions-v1.md section 3.7, ADR-139 decision 1): the
// tween bookkeeping, the pin the layout input receives while a tween runs, and the layout-property
// overlay of CSS animations. The observer that starts tweens is `layout_motion.cpp`.

#include "layout_motion_internal.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/ui/frame/layout_motion.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string>

namespace tessera::ui::frame {
namespace {

std::string px_text(float value) {
    char buffer[32] = {};
    const std::to_chars_result result = std::to_chars(buffer, buffer + 31, std::max(value, 0.0f));
    std::string text;
    text.assign(buffer, result.ptr);
    text += "px";
    return text;
}

// Nodes of `scope`'s subtree, counted up to `cap`.
std::uint32_t count_nodes(const Node& scope, std::uint32_t cap) {
    std::uint32_t count = 1;
    for (const auto& child : scope.live_children()) {
        if (count >= cap) {
            break;
        }
        count += count_nodes(*child, cap - count);
    }
    return count;
}

} // namespace

bool LayoutMotion::begin_tween(Entry& entry, const Node& node, float from_w, float from_h) {
    const Node& scope = node.parent() != nullptr ? *node.parent() : node;
    const NodeId parent = scope.id();
    Charge* charge = nullptr;
    for (Charge& candidate : charges_) {
        if (candidate.parent == parent) {
            charge = &candidate;
            break;
        }
    }
    if (charge == nullptr) {
        const std::uint32_t cost = count_nodes(scope, budget_ + 1);
        std::uint64_t used = cost;
        for (const Charge& candidate : charges_) {
            used += candidate.cost;
        }
        if (used > budget_) {
            // The node lands on its final size now; the nodes already animating keep going.
            report("TESSERA_ANIM_LAYOUT_BUDGET");
            return false;
        }
        charges_.push_back(Charge{parent, cost, 0});
        charge = &charges_.back();
    }
    ++charge->users;
    entry.parent = parent;
    entry.tweening = true;
    entry.fresh = true;
    entry.elapsed = 0.0;
    entry.from_w = from_w;
    entry.from_h = from_h;
    entry.cur_w = from_w;
    entry.cur_h = from_h;
    ++size_active_;
    return true;
}

void LayoutMotion::end_tween(Entry& entry) {
    if (!entry.tweening) {
        return;
    }
    entry.tweening = false;
    --size_active_;
    for (std::size_t i = 0; i < charges_.size(); ++i) {
        if (charges_[i].parent == entry.parent) {
            if (--charges_[i].users == 0) {
                charges_.erase(charges_.begin() + static_cast<std::ptrdiff_t>(i));
            }
            break;
        }
    }
}

void LayoutMotion::apply_tween(Entry& entry) {
    const double t = std::clamp(entry.elapsed / kDurationSeconds, 0.0, 1.0);
    const float eased = animation::ease(easing_, static_cast<float>(t));
    entry.cur_w = entry.from_w + (entry.to_w - entry.from_w) * eased;
    entry.cur_h = entry.from_h + (entry.to_h - entry.from_h) * eased;
}

bool LayoutMotion::shapes(NodeId id) const {
    const auto found = entries_.find(id);
    if (found != entries_.end() && found->second.tweening) {
        return true;
    }
    return css_.contains(id) ||
           std::find(released_.begin(), released_.end(), id) != released_.end();
}

void LayoutMotion::advance(double dt, std::vector<NodeId>& ids) {
    released_.clear();
    if (size_active_ == 0) {
        return;
    }
    for (auto& [id, entry] : entries_) {
        if (!entry.tweening) {
            continue;
        }
        if (entry.fresh) {
            entry.fresh = false; // the first size is the one the observer left on screen
        } else {
            entry.elapsed += dt;
        }
        if (entry.elapsed >= kDurationSeconds) {
            end_tween(entry); // the layout round after this one is the natural one
            released_.push_back(id);
        } else {
            apply_tween(entry);
        }
        ids.push_back(id);
    }
}

bool LayoutMotion::drop_size() {
    bool dropped = false;
    for (auto& [id, entry] : entries_) {
        if (!entry.tweening) {
            continue;
        }
        end_tween(entry);
        released_.push_back(id);
        dropped = true;
    }
    return dropped;
}

void LayoutMotion::shaped_ids(std::vector<NodeId>& ids) const {
    for (const auto& [id, entry] : entries_) {
        if (entry.tweening) {
            ids.push_back(id);
        }
    }
    for (const auto& [id, declarations] : css_) {
        (void)declarations;
        ids.push_back(id);
    }
    for (const NodeId id : released_) {
        ids.push_back(id);
    }
}

bool LayoutMotion::animation_owns_size(const animation::AnimationRuntime& runtime,
                                       NodeId id) const {
    for (const animation::AnimationEntry& entry : runtime.entries()) {
        if (entry.target != id) {
            continue;
        }
        if (detail::is_motion_layout_property(entry.property)) {
            return true;
        }
        for (const style::KeyframeStep& step : entry.keyframes.steps) {
            for (const style::Declaration& declaration : step.declarations) {
                if (style::property_id(declaration.property) == style::PropertyId::Width ||
                    style::property_id(declaration.property) == style::PropertyId::Height) {
                    return true;
                }
            }
        }
    }
    return false;
}

void LayoutMotion::shape_style(const Node& node, style::ComputedStyle& style) {
    if (suspended_) {
        return;
    }
    const auto found = entries_.find(node.id());
    if (found != entries_.end() && found->second.tweening) {
        // The used box is the border box: pin both axes, and release every constraint that would
        // keep the tweened size from showing (a collapse passes through zero).
        const Entry& entry = found->second;
        const std::string width = px_text(entry.cur_w);
        const std::string height = px_text(entry.cur_h);
        style.set("box-sizing", "border-box");
        style.set("width", width);
        style.set("height", height);
        style.set("min-width", "0px");
        style.set("min-height", "0px");
        style.set("max-width", "none");
        style.set("max-height", "none");
        style.set("flex-grow", "0");
        style.set("flex-shrink", "0");
        style.set("flex-basis", "auto");
    }
    const auto overlay = css_.find(node.id());
    if (overlay == css_.end()) {
        return;
    }
    // A `display` transition (allow-discrete) keeps its box on any node: it is not an animation of
    // a layout value, so it needs no `layout-animation`.
    bool other = false;
    for (const style::Declaration& declaration : overlay->second) {
        if (style::keyword_equals(declaration.property, "display")) {
            style.set(declaration.property, declaration.value);
        } else {
            other = true;
        }
    }
    if (!other) {
        return;
    }
    if (detail::motion_modes_of(style).size || node.presence_exiting()) {
        for (const style::Declaration& declaration : overlay->second) {
            style.set(declaration.property, declaration.value);
        }
        return;
    }
    if (ignored_reported_.size() >= 256) {
        ignored_reported_.clear();
    }
    if (ignored_reported_.insert(node.id()).second) {
        report("TESSERA_ANIM_LAYOUT_PROPERTY");
    }
}

void LayoutMotion::collect_css(const std::vector<animation::AnimationSample>& samples,
                               std::vector<NodeId>& ended) {
    if (samples.empty() && css_.empty() && css_previous_.empty()) {
        return;
    }
    css_previous_.swap(css_);
    css_.clear();
    for (const animation::AnimationSample& sample : samples) {
        for (const style::Declaration& declaration : sample.declarations) {
            if (detail::is_motion_layout_property(declaration.property) ||
                style::keyword_equals(declaration.property, "display")) {
                css_[sample.target].push_back(declaration);
            }
        }
    }
    for (const auto& [id, declarations] : css_previous_) {
        (void)declarations;
        if (!css_.contains(id)) {
            ended.push_back(id);
            released_.push_back(id);
        }
    }
}

} // namespace tessera::ui::frame
