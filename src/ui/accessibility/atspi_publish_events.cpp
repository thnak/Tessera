// SPDX-License-Identifier: MIT
//
// The events a new snapshot implies over the one it replaces (docs/specs/accessibility-v1.md
// section 12.1). The app publishes whole trees, so the bridge is where "focus moved" and "this box
// was resized" become known. Nodes are matched by scene id; events carry the new tree's indices.

#include "tessera/ui/accessibility/atspi_bridge.hpp"

#include <algorithm>
#include <array>

namespace tessera::ui::a11y {
namespace {

struct StateName {
    State state;
    std::string_view name;
    bool set_means; // the AT-SPI state's value when the snapshot bit is set
};

constexpr std::array<StateName, 6> kStateNames{{
    {State::Disabled, "enabled", false},
    {State::Disabled, "sensitive", false},
    {State::Checked, "checked", true},
    {State::Selected, "selected", true},
    {State::Expanded, "expanded", true},
    {State::Invalid, "invalid-entry", true},
}};

bool same_rect(const A11yNode& a, const A11yNode& b) {
    return a.bounds.x == b.bounds.x && a.bounds.y == b.bounds.y &&
           a.bounds.width == b.bounds.width && a.bounds.height == b.bounds.height;
}

} // namespace

void AtspiBridge::post_tree_events(const A11ySnapshot& next) {
    if (snapshot_.nodes.empty()) {
        return; // the first tree is not a change
    }
    previous_ids_.clear();
    for (std::size_t index = 0; index < snapshot_.nodes.size(); ++index) {
        previous_ids_.emplace_back(snapshot_.nodes[index].id, static_cast<A11yIndex>(index));
    }
    std::sort(previous_ids_.begin(), previous_ids_.end());
    const auto previous = [this](NodeId id) -> const A11yNode* {
        const auto found = std::lower_bound(previous_ids_.begin(), previous_ids_.end(), id,
                                            [](const std::pair<NodeId, A11yIndex>& entry,
                                               NodeId key) { return entry.first < key; });
        if (found == previous_ids_.end() || found->first != id) {
            return nullptr;
        }
        return &snapshot_.nodes[found->second];
    };

    // Focus first, loss before gain: the queue is bounded, and a screen reader needs these most.
    A11yIndex gained = kInvalidIndex;
    for (std::size_t index = 0; index < next.nodes.size(); ++index) {
        const A11yNode& node = next.nodes[index];
        const A11yNode* const old = previous(node.id);
        const bool was = old != nullptr && has_state(old->states, State::Focused);
        const bool is = has_state(node.states, State::Focused);
        if (was && !is) {
            (void)post_event(make_state_event(static_cast<A11yIndex>(index), "focused", false));
        } else if (is && !was) {
            gained = static_cast<A11yIndex>(index);
        }
    }
    if (gained != kInvalidIndex) {
        (void)post_event(make_focus_event(gained));
    }

    for (std::size_t index = 0; index < next.nodes.size(); ++index) {
        const A11yNode& node = next.nodes[index];
        const A11yNode* const old = previous(node.id);
        if (old == nullptr) {
            continue;
        }
        const auto at = static_cast<A11yIndex>(index);
        for (const StateName& entry : kStateNames) {
            const bool is = has_state(node.states, entry.state);
            if (is != has_state(old->states, entry.state)) {
                (void)post_event(make_state_event(at, entry.name, is == entry.set_means));
            }
        }
        if (name_of(node) != name_of(*old)) {
            (void)post_event(make_property_event(at, "accessible-name", name_of(node)));
        }
        if (value_of(node) != value_of(*old)) {
            (void)post_event(make_property_event(at, "accessible-value", value_of(node)));
        }
        if (!same_rect(node, *old)) {
            (void)post_event(make_bounds_event(at));
        }
    }
}

} // namespace tessera::ui::a11y
