// SPDX-License-Identifier: MIT
//
// Cross-node extent machinery (issue #1326 slice 3c). See static_selection_extent.hpp for the
// contract. Why these live here rather than in static_selection.cpp or the select-all TU: the
// press path, the Ctrl+A path and the copy path all meet at the same three rules - how an
// extent paints (fan-out), how its offsets resolve against live text (clamp), and how its
// segments join into clipboard text - and a rule stated once cannot drift between them.

#include "node_lookup.hpp"
#include "static_selection_extent.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/text/selection_controller.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui {
namespace {

using text::SelectionRange;

// The node's painted text, or nullopt when it carries no text payload at all.
const std::string* text_of(const Node& node) {
    const std::optional<PaintData>& data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Text) {
        return nullptr;
    }
    return &data->text;
}

bool has_spans(const Node& node) {
    const std::optional<PaintData>& data = node.paint_data();
    return data.has_value() && !data->spans().empty();
}

bool is_ascii_space(char ch) noexcept {
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
}

// Whether the node's computed `white-space` preserves edges (pre / pre-wrap / break-spaces).
// This stack has no `white-space-collapse` property, so the collapse modes are exactly the
// complement: normal, nowrap, and the initial value (no specified value) all collapse. The
// keyword read is case-insensitive with surrounding whitespace trimmed, matching the layout
// engine's own `display` read in the scope collector.
bool preserves_edges(const BridgeState& state, const Node& node) {
    paint::StyleProvider* const styles = styles_of(state);
    if (styles == nullptr) {
        return false;
    }
    const style::StyleValue value =
        styles->resolve(node).keyword_or_raw(style::PropertyId::WhiteSpace);
    if (!value) {
        return false;
    }
    std::string lowered;
    lowered.reserve(value->size());
    for (const char ch : *value) {
        lowered.push_back(ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch);
    }
    const std::size_t first = lowered.find_first_not_of(" \t\r\n\f\v");
    if (first == std::string::npos) {
        return false;
    }
    const std::size_t last = lowered.find_last_not_of(" \t\r\n\f\v");
    const std::string_view keyword(lowered.data() + first, last - first + 1);
    return keyword == "pre" || keyword == "pre-wrap" || keyword == "break-spaces";
}

// Sets (or clears) `node`'s selection decoration to [begin, end). Returns false when the
// payload is untouched (not a text node, or already exactly this decoration).
bool set_decoration(Node& node, std::size_t begin, std::size_t end, bool readable,
                    bool start_handle, bool end_handle) {
    std::optional<PaintData> data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Text) {
        return false;
    }
    if (!readable) {
        if (!data->decoration().has_value()) {
            return false;
        }
        data->decoration_mut() = std::nullopt;
        node.set_paint_data(std::move(*data));
        return true;
    }
    TextDecoration decoration;
    decoration.caret_byte_offset = end;
    decoration.caret_visible = false;
    decoration.selection_begin = begin;
    decoration.selection_end = end;
    decoration.show_start_handle = start_handle;
    decoration.show_end_handle = end_handle;
    const bool unchanged = data->decoration().has_value() && *data->decoration() == decoration;
    if (unchanged) {
        return false;
    }
    data->decoration_mut() = std::move(decoration);
    node.set_paint_data(std::move(*data));
    return true;
}

// Resolves snapshot entry `index` to its live node under `root` (same node, same serial), or
// nullptr when dead. This is `validate_scope_offset`'s identity half, returning the node so
// the caller can read live text without a second lookup.
Node* live_entry_node(const BridgeState& state, Node& root, std::uint32_t index) {
    if (index >= state.scope.entries.size()) {
        return nullptr;
    }
    const ScopeEntry& entry = state.scope.entries[index];
    Node* node = find_node_in(root, entry.id);
    if (node == nullptr || node->serial() != entry.serial) {
        return nullptr;
    }
    return node;
}

} // namespace

StaticSelectionRange extent_range_of(const BridgeState& state) {
    StaticSelectionRange installed;
    if (state.extent_first >= state.scope.entries.size() || state.scope.entries.empty()) {
        return {};
    }
    installed.node = state.scope.entries[state.extent_first].id;
    installed.begin = state.extent_begin;
    installed.end = state.extent_end;
    installed.extent = true;
    installed.scope_first = state.extent_first;
    installed.scope_last = state.extent_last;
    return installed;
}

bool extent_unchanged(const BridgeState& state) noexcept {
    return state.have_published && state.published_first == state.extent_first &&
           state.published_begin == state.extent_begin &&
           state.published_last == state.extent_last && state.published_end == state.extent_end;
}

bool clamped_extent(const BridgeState& state, const Node& root, std::size_t& begin,
                    std::size_t& end) noexcept {
    begin = state.extent_begin;
    end = state.extent_end;
    if (state.scope.entries.empty()) {
        return false;
    }
    for (std::uint32_t index = state.extent_first; index <= state.extent_last; ++index) {
        const ScopeValidation first = validate_scope_offset(state.scope, root, index, 0);
        if (!first.alive) {
            return false;
        }
    }
    const ScopeValidation first =
        validate_scope_offset(state.scope, root, state.extent_first, state.extent_begin);
    const ScopeValidation last =
        validate_scope_offset(state.scope, root, state.extent_last, state.extent_end);
    if (!first.alive || !last.alive) {
        return false;
    }
    begin = first.clamped_offset;
    end = last.clamped_offset;
    return true;
}

void clear_all_decorations(BridgeState& state, Node& root) {
    for (const NodeId id : state.decorated_ids) {
        if (Node* node = find_node_in(root, id)) {
            (void)set_decoration(*node, 0, 0, false, false, false);
        }
    }
    state.decorated_ids.clear();
    if (state.decorated_id != 0) {
        if (Node* node = find_node_in(root, state.decorated_id)) {
            (void)set_decoration(*node, 0, 0, false, false, false);
        }
        state.decorated_id = 0;
    }
    state.have_published = false;
    state.published_first = 0;
    state.published_begin = 0;
    state.published_last = 0;
    state.published_end = 0;
}

bool publish_extent(BridgeState& state, Node& root) {
    if (state.scope.entries.empty() || state.extent_last >= state.scope.entries.size() ||
        state.extent_first > state.extent_last) {
        clear_all_decorations(state, root);
        state.controller.clear();
        state.extent_installed = false;
        return false;
    }
    // One scope walk per changed publish: resolve every covered entry once, in snapshot
    // order. The drag gate (extent_unchanged) keeps this off unchanged pointer moves, so
    // the cost never lands per move node-find.
    std::vector<NodeId> covered;
    covered.reserve(state.scope.entries.size());
    bool drop_extent = false;
    for (std::uint32_t index = state.extent_first; index <= state.extent_last; ++index) {
        Node* node = live_entry_node(state, root, index);
        if (node == nullptr) {
            drop_extent = true;
            break;
        }
        covered.push_back(node->id());
        const bool endpoint = index == state.extent_first || index == state.extent_last;
        const bool spans = has_spans(*node);
        if (endpoint && spans) {
            // An endpoint that gained spans cannot paint, and a range whose anchor end
            // cannot paint is not a settled range: drop the whole extent.
            drop_extent = true;
            break;
        }
        const std::string* text = text_of(*node);
        const std::size_t size = text != nullptr ? text->size() : 0;
        std::size_t seg_begin = 0;
        std::size_t seg_end = size;
        if (index == state.extent_first) {
            seg_begin = std::min(state.extent_begin, size);
        }
        if (index == state.extent_last) {
            seg_end = std::min(state.extent_end, size);
        }
        const bool readable = !spans && seg_end > seg_begin;
        (void)set_decoration(*node, seg_begin, seg_end, readable,
                             state.touch_handles && index == state.extent_first,
                             state.touch_handles && index == state.extent_last);
    }
    if (drop_extent) {
        clear_all_decorations(state, root);
        state.controller.clear();
        state.extent_installed = false;
        return false;
    }
    // Clear nodes the previous extent decorated that this one does not cover.
    for (const NodeId id : state.decorated_ids) {
        if (std::find(covered.begin(), covered.end(), id) == covered.end()) {
            if (Node* node = find_node_in(root, id)) {
                (void)set_decoration(*node, 0, 0, false, false, false);
            }
        }
    }
    state.decorated_ids = std::move(covered);
    state.decorated_id = state.scope.entries[state.extent_first].id;
    state.published_first = state.extent_first;
    state.published_begin = state.extent_begin;
    state.published_last = state.extent_last;
    state.published_end = state.extent_end;
    state.have_published = true;
    ++state.publish_count;
    return true;
}

bool join_extent_copy(const BridgeState& state, const Node& root, std::string& out) {
    out.clear();
    if (state.scope.entries.empty() || state.extent_first > state.extent_last ||
        state.extent_last >= state.scope.entries.size()) {
        return false;
    }
    std::size_t clamped_begin = 0;
    std::size_t clamped_end = 0;
    if (!clamped_extent(state, root, clamped_begin, clamped_end)) {
        return false; // a dead covered entry makes the whole extent unreadable
    }

    bool first_segment = true;
    for (std::uint32_t index = state.extent_first; index <= state.extent_last; ++index) {
        const ScopeEntry& entry = state.scope.entries[index];
        Node* node = find_node_in(const_cast<Node&>(root), entry.id);
        if (node == nullptr || node->serial() != entry.serial) {
            out.clear();
            return false;
        }
        const std::string* text = text_of(*node);
        if (text == nullptr) {
            out.clear();
            return false;
        }
        std::size_t seg_begin = 0;
        std::size_t seg_end = text->size();
        if (index == state.extent_first) {
            seg_begin = clamped_begin;
        }
        if (index == state.extent_last) {
            seg_end = clamped_end;
        }
        if (seg_end < seg_begin) {
            seg_end = seg_begin;
        }
        std::string_view segment(text->data() + seg_begin, seg_end - seg_begin);
        if (!preserves_edges(state, *node)) {
            while (!segment.empty() && is_ascii_space(segment.front())) {
                segment.remove_prefix(1);
            }
            while (!segment.empty() && is_ascii_space(segment.back())) {
                segment.remove_suffix(1);
            }
        }
        const bool joiner = !first_segment && entry.block_before;
        const std::size_t needed = joiner ? 1 : 0;
        // Early size check: the whole copy fails oversize, never truncates. (Named
        // constant rather than `hal::kMaxClipboardBytes`: the join must refuse at the
        // same bound the clipboard enforces, and the qualified name keeps that intent
        // greppable beside the hal header.)
        constexpr std::size_t kMaxJoinedBytes = hal::kMaxClipboardBytes;
        if (out.size() + needed + segment.size() > kMaxJoinedBytes) {
            out.clear();
            return false;
        }
        if (joiner) {
            out.push_back('\n');
        }
        out.append(segment);
        first_segment = false;
    }
    return true;
}

} // namespace tessera::ui
