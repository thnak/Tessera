// SPDX-License-Identifier: MIT

#include "a11y_aria.hpp"
#include "a11y_geometry.hpp"
#include "a11y_role_traits.hpp"
#include "a11y_table_build.hpp"
#include "a11y_text.hpp"
#include "a11y_text_resolution.hpp"
#include "tessera/foundation/value/keyword.hpp"
#include "tessera/schema/intrinsics.hpp"
#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <string>
#include <string_view>

namespace tessera::ui::a11y {
namespace {

using detail::aria_count;
using detail::aria_hidden;
using detail::aria_modal;
using detail::aria_value;
using detail::intersect;
using detail::intersects;
using detail::is_scrollable;
using detail::last_modal;
using detail::live_for;
using detail::scrollport_rect;
using rendering::rhi::Rect;

// Deep trees are bounded rather than recursed without limit; exceeding it reports truncation.
constexpr std::size_t kMaxDepth = 128;

bool is_ancestor(const Node& ancestor, const Node& node) {
    for (const Node* current = node.parent(); current != nullptr; current = current->parent()) {
        if (current == &ancestor) {
            return true;
        }
    }
    return false;
}

// display:none removes the node and its subtree; visibility:hidden/collapse does the same for this
// slice (the semantics model has no hidden-but-laid-out entry yet).
bool style_hidden(const style::ComputedStyle& style) {
    const std::string_view display = style.typed_keyword(style::PropertyId::Display);
    if (!display.empty()) {
        if (display == "none") {
            return true;
        }
    } else if (const auto text = style.keyword_or_raw(style::PropertyId::Display);
               text != nullptr && detail::equal_ci(detail::trim(*text), "none")) {
        return true;
    }
    const std::string_view visibility = style.typed_keyword(style::PropertyId::Visibility);
    if (!visibility.empty()) {
        return visibility == "hidden" || visibility == "collapse";
    }
    if (const auto text = style.keyword_or_raw(style::PropertyId::Visibility)) {
        const std::string_view value = detail::trim(*text);
        if (detail::equal_ci(value, "hidden") || detail::equal_ci(value, "collapse")) {
            return true;
        }
    }
    return false;
}

bool focusable_state(const Node& node, bool disabled) {
    return node.focusable() && !disabled;
}

bool disabled_state(const Node& node) {
    if (node.aria_disabled()) {
        return true;
    }
    return style::has_state(node.pseudo_state(), style::PseudoState::Disabled);
}

Action actions_for(Role role, bool disabled, bool focusable, bool scrollable) {
    Action actions = Action::None;
    if (focusable) {
        actions = actions | Action::Focus;
    }
    if (!disabled) {
        const detail::RoleTraits& traits = detail::role_traits(role);
        if (traits.press) {
            actions = actions | Action::Press;
        }
        if (traits.set_value) {
            actions = actions | Action::SetValue;
        }
        if (scrollable) {
            actions = actions | Action::Scroll;
        }
    }
    return actions;
}

State states_for(Role /*role*/, bool focusable, bool focused, bool disabled, const Node& node) {
    State states = State::None;
    if (focusable) {
        states = states | State::Focusable;
    }
    if (focused) {
        states = states | State::Focused;
    }
    if (disabled) {
        states = states | State::Disabled;
    }
    if (node.aria_selected()) {
        states = states | State::Selected;
    }
    if (style::has_state(node.pseudo_state(), style::PseudoState::Checked) || node.aria_checked()) {
        states = states | State::Checked;
    }
    if (node.aria_expandable()) {
        states = states | State::Expandable;
    }
    if (node.aria_expanded()) {
        states = states | State::Expanded;
    }
    if (node.aria_current()) {
        states = states | State::Current;
    }
    // `aria-haspopup` (`true`, `menu`, `listbox`, `tree`, `grid`, `dialog`) says the control opens
    // a popup; empty and `false` do not.
    if (node.aria_has_popup()) {
        states = states | State::HasPopup;
    }
    // `aria-invalid` is `true`, `grammar` or `spelling` in an error state and `false` otherwise
    // (WAI-ARIA 1.2 section 6.6.2); a missing value is not invalid.
    if (node.aria_invalid()) {
        states = states | State::Invalid;
    }
    return states;
}

// Explicit role wins (an unknown explicit role degrades to Generic and does not fall back);
// otherwise the schema's impliedRole for the element kind; otherwise Generic.
Role derive_role(const Node& node) {
    if (!node.role().empty()) {
        return detail::role_from_aria(node.role_kind());
    }
    if (!node.element_kind().empty()) {
        if (const schema::ElementRow* row = schema::find_element(node.element_kind())) {
            return role_from_string(row->implied_role);
        }
    }
    return Role::Generic;
}

// Copies at most kMaxTextBytes - 1 bytes at a UTF-8 code-point boundary and NUL-terminates.
void store_text(std::array<char, kMaxTextBytes>& out, std::string_view text,
                std::size_t& truncated) {
    if (text.size() >= kMaxTextBytes) {
        std::size_t end = kMaxTextBytes - 1;
        while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
            --end;
        }
        text = text.substr(0, end);
        ++truncated;
    }
    std::fill(out.begin(), out.end(), '\0');
    std::copy(text.begin(), text.end(), out.begin());
}

class Builder {
public:
    Builder(Node& root, StyleProvider& styles, A11ySnapshot& out, const BuildOptions& options)
        : root_(root),
          styles_(styles),
          out_(out),
          limit_(std::min(options.max_nodes, kMaxNodes)),
          focused_id_(options.focused_id),
          collection_position_(options.collection_position),
          semantics_source_(options.semantics) {}

    BuildStats run() {
        out_.nodes.clear();
        // The tree and the selection travel together; a build that kept the previous selection
        // could pair it with a different tree (issue #1326 tail T3b). The snapshot source fills
        // the current one after the walk.
        out_.selection.clear();
        if (out_.nodes.capacity() < limit_) {
            out_.nodes.reserve(limit_);
        }
        std::uint64_t modal_visits = 0;
        // No node anywhere carries `aria-modal`, so there is no dialog to find: skip the walk,
        // which visited every node of the scene on every build.
        modal_ = scene_aria_modal_count() == 0 ? nullptr : last_modal(root_, modal_visits);
        ui::perf::bump(ui::perf::Counter::A11yBuild);
        ui::perf::bump(ui::perf::Counter::A11yModalVisits, modal_visits);
        std::optional<Rect> clip;
        visit(root_, clip, 0, kInvalidIndex);
        detail::clear_unplaced_cells(out_.nodes);
        stats_.emitted = out_.nodes.size();
        return stats_;
    }

private:
    // Visits `node` and links what it emits to `parent` (`kInvalidIndex` for the root).
    void visit(Node& node, const std::optional<Rect>& clip, std::size_t depth, A11yIndex parent) {
        ++stats_.visited;
        if (!node.rendered() || node.presence_exiting()) {
            // Exiting presence nodes leave the accessibility tree at the commit
            // (element-transitions v1 section 3.4), while remaining painted and in the automation
            // snapshot.
            ++stats_.skipped_invisible;
            return;
        }
        if (depth >= kMaxDepth) {
            ++stats_.dropped_nodes;
            stats_.truncated = true;
            return;
        }
        // A modal dialog makes everything that precedes it in tree order inert (its ancestors stay,
        // they lead to it). Content after it paints above it, so toasts and tooltips stay exposed.
        if (&node == modal_) {
            modal_reached_ = true;
        } else if (modal_ != nullptr && !modal_reached_ && !is_ancestor(node, *modal_)) {
            ++stats_.skipped_inert;
            return;
        }
        if (aria_hidden(node)) {
            ++stats_.skipped_aria_hidden;
            return;
        }
        // Outside the clip a boxed node is dropped whatever its style says, so the geometry test
        // comes first: it spares a scrolled-out row (a list holds thousands) the style lookup and
        // copy. A node with no area may be a `display: contents` box, which its style decides.
        const Rect bounds = node.world_bounds();
        const bool empty = bounds.width <= 0.0f || bounds.height <= 0.0f;
        if (!empty && clip && !intersects(bounds, *clip)) {
            ++stats_.skipped_clipped;
            return;
        }
        const style::ComputedStyle style = styles_.compute(node);
        if (style_hidden(style)) {
            ++stats_.skipped_style_hidden;
            return;
        }
        // A `display: contents` box (every component host, ADR-136) has no area of its own, but
        // its children are laid out: they are read as children of its parent. One that carries a
        // role is still emitted, so the role is not lost.
        const bool contents =
            empty && style.keyword(style::PropertyId::Display) == style::Keyword::Contents;
        if (contents && parent != kInvalidIndex && derive_role(node) == Role::Generic) {
            visit_children(node, clip, depth, parent);
            return;
        }
        if (!contents && empty && clip && !intersects(bounds, *clip)) {
            ++stats_.skipped_clipped;
            return;
        }
        if (out_.nodes.size() >= limit_) {
            ++stats_.dropped_nodes;
            stats_.truncated = true;
            return;
        }

        // The hosted element's announcement (section 10, slice 4) outranks only the schema-implied
        // role: an explicit author `node.role()` still wins over it (see `derive_role`). A
        // presentation/none from the element is decorative like any author one - the element is a
        // leaf, so skipping the subtree skips nothing but itself.
        std::optional<NodeSemantics> element_semantics;
        if (semantics_source_) {
            element_semantics = semantics_source_(node.id());
        }
        Role role = derive_role(node);
        if (element_semantics.has_value() && node.role().empty() &&
            !element_semantics->role.empty()) {
            role = role_from_string(element_semantics->role);
        }
        if (role == Role::Presentation) {
            // Decorative nodes are ignored together with their subtree (children indices stay
            // exact; there is no hoisting in this slice).
            ++stats_.skipped_decorative;
            return;
        }
        if (empty && !contents) {
            ++stats_.skipped_zero_size;
            return;
        }

        const std::size_t index = out_.nodes.size();
        out_.nodes.emplace_back();
        fill_node(out_.nodes.back(), node, role, bounds, element_semantics);
        if (parent != kInvalidIndex) {
            A11yNode& above = out_.nodes[parent];
            above.children_mut()[above.child_count] = static_cast<A11yIndex>(index);
            ++above.child_count;
        }

        std::optional<Rect> child_clip = clip;
        if (is_scrollable(node)) {
            const Rect scrollport = scrollport_rect(node);
            child_clip = clip ? intersect(*clip, scrollport) : scrollport;
            if (child_clip->width <= 0.0f || child_clip->height <= 0.0f) {
                // Nothing in this scroll container is visible.
                ++stats_.skipped_clipped;
                return;
            }
        }

        visit_children(node, child_clip, depth, static_cast<A11yIndex>(index));
        if (is_table_role(role)) {
            detail::place_table(out_.nodes, index);
        }
    }

    void visit_children(Node& node, const std::optional<Rect>& clip, std::size_t depth,
                        A11yIndex parent) {
        for (const auto& child : node.live_children()) {
            if (stats_.truncated) {
                break;
            }
            A11yNode& entry = out_.nodes[parent];
            if (entry.child_count >= kMaxChildren) {
                entry.children_truncated = true;
                ++stats_.truncated_children;
                break;
            }
            visit(*child, clip, depth + 1, parent);
        }
    }

    void fill_node(A11yNode& entry, const Node& node, Role role, const Rect& bounds,
                   const std::optional<NodeSemantics>& element_semantics) {
        const bool disabled = disabled_state(node);
        const bool focusable = focusable_state(node, disabled);
        const bool focused = focused_id_ != 0 && node.id() == focused_id_;
        entry.id = node.id();
        entry.automation_id = node.automation_id();
        entry.role = role;
        entry.states = states_for(role, focusable, focused, disabled, node);
        entry.actions = actions_for(role, disabled, focusable, is_scrollable(node));
        entry.live = live_for(node, role);
        // A node's position in its collection, when the caller supplied a source that knows. The
        // default stays zero for anything that is not an item, which is every node in a tree with
        // no virtualized list.
        if (collection_position_) {
            if (const std::optional<CollectionPosition> position =
                    collection_position_(node.id())) {
                entry.collection_mut() = *position;
            }
        }
        // The author's (or a windowed list's) own `aria-setsize`/`aria-posinset` is the fallback
        // when no source claimed the node, so a windowed row reports its place in the whole list.
        if (entry.collection().set_size == 0) {
            const std::size_t set_size = aria_count(node, "aria-setsize");
            if (set_size != 0) {
                entry.collection_mut().set_size = set_size;
                const std::size_t pos = aria_count(node, "aria-posinset");
                entry.collection_mut().pos_in_set = pos != 0 ? pos : 1;
            }
        }
        if (const std::size_t level = aria_count(node, "aria-level"); level != 0) {
            entry.level_mut() =
                static_cast<std::uint16_t>(std::min<std::size_t>(level, UINT16_MAX));
        }
        if (const std::string_view sort = detail::aria_value(node, "aria-sort"); !sort.empty()) {
            const Sort state = detail::equal_ci(sort, "ascending")    ? Sort::Ascending
                               : detail::equal_ci(sort, "descending") ? Sort::Descending
                               : detail::equal_ci(sort, "other")      ? Sort::Other
                                                                      : Sort::None;
            if (state != Sort::None) {
                entry.sort_mut() = state;
            }
        }
        if (detail::is_cell_role(role)) {
            detail::init_cell_spans(entry, aria_value(node, "aria-colspan"),
                                    aria_value(node, "aria-rowspan"));
        }
        entry.bounds = bounds;
        store_text(entry.name_mut(), detail::resolve_name(root_, node, role, element_semantics),
                   stats_.truncated_text);
        store_text(entry.value_mut(), detail::resolve_value(node, role, element_semantics),
                   stats_.truncated_text);
        store_text(entry.description_mut(),
                   detail::resolve_description(root_, node, element_semantics),
                   stats_.truncated_text);
    }

    Node& root_;
    StyleProvider& styles_;
    A11ySnapshot& out_;
    std::size_t limit_;
    NodeId focused_id_;
    // Where a node sits in a collection; empty when the caller has no virtualized list.
    CollectionPositionSource collection_position_;
    // What a hosted custom element announces at a node (section 10, slice 4); empty when the
    // caller has no element bridge - every node derives plainly then.
    NodeSemanticsSource semantics_source_;
    const Node* modal_ = nullptr;
    bool modal_reached_ = false;
    BuildStats stats_;
};

} // namespace

std::string_view name_of(const A11yNode& node) {
    return std::string_view(node.name().data());
}

std::string_view value_of(const A11yNode& node) {
    return std::string_view(node.value().data());
}

std::string_view description_of(const A11yNode& node) {
    return std::string_view(node.description().data());
}

BuildStats build_a11y_tree(Node& root, StyleProvider& styles, A11ySnapshot& out,
                           const BuildOptions& options) {
    Builder builder(root, styles, out, options);
    return builder.run();
}

A11yIndex find_by_automation_id(const A11ySnapshot& snapshot, std::uint64_t automation_id) {
    if (automation_id == 0) {
        return kInvalidIndex;
    }
    for (std::size_t index = 0; index < snapshot.nodes.size(); ++index) {
        if (snapshot.nodes[index].automation_id == automation_id) {
            return static_cast<A11yIndex>(index);
        }
    }
    return kInvalidIndex;
}

A11yIndex find_by_node_id(const A11ySnapshot& snapshot, NodeId id) {
    if (id == 0) {
        return kInvalidIndex;
    }
    for (std::size_t index = 0; index < snapshot.nodes.size(); ++index) {
        if (snapshot.nodes[index].id == id) {
            return static_cast<A11yIndex>(index);
        }
    }
    return kInvalidIndex;
}

} // namespace tessera::ui::a11y
