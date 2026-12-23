// SPDX-License-Identifier: MIT
//
// Computed style -> scene graph, for the interaction properties the scene itself consumes:
// `pointer-events` (hit testing), `user-select` (text selection), `visibility` (rendered subtree)
// and `cursor` (the shape the app requests from the platform). The property side (z-index,
// transform, shadow reach, glass) stays in `paint::sync_scene_style`.

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/computed/cursor_value.hpp"
#include "tessera/ui/style/layout/touch_action.hpp"
#include "tessera/ui/style_apply/interaction_style_sync.hpp"

#include <cctype>
#include <string>
#include <string_view>

namespace tessera::ui::style_apply {

// The value types and grammars below are the style engine's; this file is the half that writes the
// scene (the cascade that produced the style is not linked).
using namespace tessera::ui::style;
using tessera::detail::trim;
namespace {

bool equals_lower(std::string_view text, std::string_view keyword) {
    if (text.size() != keyword.size()) {
        return false;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(text[i])) != keyword[i]) {
            return false;
        }
    }
    return true;
}

// Only an explicit/inherited `none` disables pointer input. `auto`, an unsupported value that
// stayed in the AST (reported at parse time) and a missing property all keep the node hit-testable,
// which is the CSS fallback.
bool pointer_events_enabled(style::StyleValue value) {
    if (value == nullptr) {
        return true;
    }
    return !equals_lower(trim(*value), "none");
}

// `auto` and any unsupported form resolve to `Auto`, so V1 falls back to the default selectable
// behaviour instead of blocking a gesture for a value it did not implement. `contain` is
// supported (issue #1326 slice 3b): it stores `Contain`, and because the property is inherited
// the computed value already carries it to descendants of the contain element.
UserSelect user_select_value(style::StyleValue value) {
    if (value == nullptr) {
        return UserSelect::Auto;
    }
    const std::string_view normalized = trim(*value);
    if (equals_lower(normalized, "none")) {
        return UserSelect::None;
    }
    if (equals_lower(normalized, "text")) {
        return UserSelect::Text;
    }
    if (equals_lower(normalized, "all")) {
        return UserSelect::All;
    }
    if (equals_lower(normalized, "contain")) {
        return UserSelect::Contain;
    }
    return UserSelect::Auto;
}

// `visible` and any unsupported form resolve to false, so V1 falls back to the default painted
// behaviour instead of hiding a node for a value it did not implement.
bool style_hidden_value(style::StyleValue value) {
    if (value == nullptr) {
        return false;
    }
    const std::string_view normalized = trim(*value);
    return equals_lower(normalized, "hidden") || equals_lower(normalized, "collapse");
}

// `display: none` takes the node (and its subtree) out of painting, hit testing, focus and the
// accessibility tree — the same hidden state `visibility: hidden` already mirrors onto the node,
// which is what `rendered()` reads. Layout reads the property separately, so mirroring it here
// only aligns the interaction/focus view with the layout view; unlike `visibility`, `display`
// does not inherit, so a hidden ancestor is caught by this node's own value plus the walk
// stopping at the first hidden node below.
bool display_none_value(style::StyleValue value) {
    if (value == nullptr) {
        return false;
    }
    return equals_lower(trim(*value), "none");
}

// The values a node takes from its style here, read by name once per shared style instead of once
// per node: a style is shared by thousands of nodes.
struct InteractionFacts {
    bool pointer_events = true;
    UserSelect user_select = UserSelect::Auto;
    CursorKind cursor = CursorKind::Auto;
    bool style_hidden = false;
    TouchAction touch_action = kTouchActionAuto;
};

const InteractionFacts& interaction_facts(const ComputedStyle& style) {
    return style.derived<InteractionFacts>(
        ComputedStyle::DerivedSlot::Interaction, [](const ComputedStyle& source) {
            InteractionFacts facts;
            facts.pointer_events = pointer_events_enabled(source.find("pointer-events"));
            facts.user_select = user_select_value(source.find("user-select"));
            // `parse_cursor_kind` takes an empty view as the initial value, so a missing property
            // needs no branch.
            const auto cursor_value = source.find("cursor");
            facts.cursor =
                parse_cursor_kind(cursor_value != nullptr ? *cursor_value : std::string_view{});
            facts.style_hidden = style_hidden_value(source.find("visibility")) ||
                                 display_none_value(source.find("display"));
            const auto touch_action = source.find("touch-action");
            facts.touch_action =
                touch_action != nullptr ? parse_touch_action(*touch_action) : kTouchActionAuto;
            return facts;
        });
}

// `held` is true below a node whose exit is being held: its descendants inherit `hidden` but stay
// rendered with it.
void sync_node(Node& node, InteractionStyleFn compute, void* context, SyncMemo* memo,
               const VisibilityHold& hold, bool held, InteractionStyleSyncResult& result) {
    if (!node.visible()) {
        // Invisible subtrees are neither painted nor hit tested, so their policy is irrelevant and
        // walking them would only cost style computations.
        return;
    }
    const ComputedStyle& style = compute(context, node);
    ++result.nodes;
    if (memo != nullptr && memo->hit(node.id(), style)) {
        if (!node.style_hidden()) {
            for (const auto& child : node.live_children()) {
                sync_node(*child, compute, context, memo, hold, held, result);
            }
        }
        return;
    }

    const InteractionFacts& facts = interaction_facts(style);
    const bool pointer_events = facts.pointer_events;
    if (pointer_events != node.pointer_events()) {
        node.set_pointer_events(pointer_events);
        ++result.changed_pointer_events;
    }
    // Not inherited, so the stored mask is this node's own value; the pump walks the chain.
    if (facts.touch_action != node.touch_action()) {
        node.set_touch_action(facts.touch_action);
        ++result.changed_touch_action;
    }
    const UserSelect user_select = facts.user_select;
    if (user_select != node.user_select()) {
        node.set_user_select(user_select);
        ++result.changed_user_select;
    }
    // `cursor` is inherited too, so the computed value already carries the ancestor resolution. An
    // unsupported form (`url(...)`, an unknown keyword) resolves to `auto` here as well as in the
    // parser fallback, so the platform only ever sees a shape V1 implements. `parse_cursor_kind`
    // takes an empty view as the initial value, which is why a missing property needs no branch.
    const CursorKind cursor = facts.cursor;
    if (cursor != node.cursor()) {
        node.set_cursor(cursor);
        ++result.changed_cursor;
    }
    // `visibility` is inherited, so the computed value already carries the ancestor resolution.
    // V1 hides the whole subtree (a descendant cannot re-enable with `visibility: visible`), which
    // is why the walk stops here instead of descending into a hidden node.
    bool style_hidden = facts.style_hidden;
    if (style_hidden && !node.style_hidden() && hold.holds != nullptr) {
        // A held ancestor keeps an inherited `visibility: hidden`, never an own `display: none`.
        const bool inherited = held && !display_none_value(style.find("display"));
        if (inherited || hold.holds(hold.context, node, style)) {
            style_hidden = false;
            held = true;
        }
    }
    if (style_hidden != node.style_hidden()) {
        node.set_style_hidden(style_hidden);
        ++result.changed_visibility;
    }
    // A held node is re-read every sync until its transition ends.
    if (memo != nullptr && !(held && facts.style_hidden)) {
        memo->put(node.id(), style);
    }
    if (style_hidden) {
        return;
    }

    for (const auto& child : node.live_children()) {
        sync_node(*child, compute, context, memo, hold, held, result);
    }
}

// True when the walk from the root would reach `node`: every ancestor is rendered.
bool reachable_from_root(const Node& node) {
    for (const Node* parent = node.parent(); parent != nullptr; parent = parent->parent()) {
        if (!parent->rendered()) {
            return false;
        }
    }
    return true;
}

} // namespace

InteractionStyleSyncResult sync_interaction_style_scoped(std::span<const Node* const> roots,
                                                         InteractionStyleFn compute, void* context,
                                                         SyncMemo* memo, VisibilityHold hold) {
    InteractionStyleSyncResult result;
    if (compute == nullptr) {
        return result;
    }
    if (memo != nullptr) {
        memo->begin();
    }
    for (const Node* root : roots) {
        if (reachable_from_root(*root)) {
            sync_node(const_cast<Node&>(*root), compute, context, memo, hold, false, result);
        }
    }
    // No `sweep()`: it drops every entry this walk did not touch, and a scoped walk touches only
    // the restyled subtrees, which would erase the memo for every unchanged node.
    return result;
}

InteractionStyleSyncResult sync_interaction_style(Node& root, InteractionStyleFn compute,
                                                  void* context, SyncMemo* memo,
                                                  VisibilityHold hold) {
    InteractionStyleSyncResult result;
    if (compute == nullptr) {
        return result;
    }
    if (memo != nullptr) {
        memo->begin();
    }
    sync_node(root, compute, context, memo, hold, false, result);
    if (memo != nullptr) {
        memo->sweep();
    }
    return result;
}

} // namespace tessera::ui::style_apply
