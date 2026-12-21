// SPDX-License-Identifier: MIT
//
// The accessibility-facing half of the static-selection bridge (issue #1326 tail T3b): describe
// the settled selection as plain per-node segments plus a caret, and move it from an
// AT-SPI caret/selection request. Both hooks resolve nodes by id under the live root and validate
// the construction serial captured with the selection, so a rebuilt node wearing the same id
// contributes nothing stale. The state, the collector and the publish rules stay in their own
// TUs; this one only reads them through `BridgeState` and writes the plain-data snapshot.

#include "node_lookup.hpp"
#include "static_selection_bridge.hpp" // src/app, on this target's private include path
#include "static_selection_extent.hpp"
#include "static_selection_scope.hpp"
#include "static_selection_state.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/static_selection.hpp"
#include "tessera/ui/text/selection_controller.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui {
namespace {

using text::SelectionRange;
using text::SelectionTarget;

const std::string* text_of(const Node& node) {
    const std::optional<PaintData>& data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Text) {
        return nullptr;
    }
    return &data->text;
}

// The bridge's candidate predicate (static_selection.cpp's is_candidate): Text kind, painted
// non-empty text, no inline spans, inherited `user-select` allows. Repeated here for the same
// reason the scope collector repeats it - the original is file-local, and a segment must describe
// only text the pointer paths would select.
bool is_candidate(const Node& node) {
    if (node.element_kind() != ElementKind::Text) {
        return false;
    }
    const std::string* text = text_of(node);
    if (text == nullptr || text->empty()) {
        return false;
    }
    if (!node.paint_data()->spans().empty()) {
        return false;
    }
    return node.text_selection_allowed();
}

// Whether `node` is the node the captured selection named: alive, still a candidate, rendered,
// and (when the selection recorded a serial) the same construction.
bool live_selection_node(const Node& node, std::uint32_t serial) {
    if (!node.rendered() || !is_candidate(node)) {
        return false;
    }
    if (serial != 0 && node.serial() != serial) {
        return false;
    }
    return true;
}

// Sets (or clears) `node`'s selection decoration to [begin, end). Mirrors the other bridge TUs'
// publish rule: a readable range paints, anything else removes the decoration.
void set_decoration(Node& node, std::size_t begin, std::size_t end, bool readable) {
    std::optional<PaintData> data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Text) {
        return;
    }
    if (!readable) {
        if (data->decoration().has_value()) {
            data->decoration_mut() = std::nullopt;
            node.set_paint_data(std::move(*data));
        }
        return;
    }
    TextDecoration decoration;
    decoration.caret_byte_offset = end;
    decoration.caret_visible = false;
    decoration.selection_begin = begin;
    decoration.selection_end = end;
    // An accessibility request is not a touch gesture: no grab dots (BridgeState::touch_handles).
    decoration.show_start_handle = false;
    decoration.show_end_handle = false;
    data->decoration_mut() = decoration;
    node.set_paint_data(std::move(*data));
}

// Appends one segment, clamping its offsets to `text_bytes`. Returns false when the snapshot is
// full (a refusal for the caller to translate) and true otherwise. An empty range (a collapsed
// caret) contributes no segment; the caret fields still describe it.
bool append_segment(StaticSelectionSnapshot& out, NodeId node, std::uint32_t serial,
                    std::size_t begin, std::size_t end, std::size_t text_bytes) {
    const auto length = static_cast<std::uint32_t>(std::min(text_bytes, std::size_t{0xFFFFFFFF}));
    std::uint32_t first = static_cast<std::uint32_t>(std::min(begin, text_bytes));
    std::uint32_t last = static_cast<std::uint32_t>(std::min(end, text_bytes));
    if (last < first) {
        std::swap(first, last);
    }
    if (first == last) {
        return true;
    }
    if (out.count >= kMaxStaticSelectionSegments) {
        out.clear();
        return false;
    }
    StaticSelectionSegment& segment = out.segments[out.count++];
    segment.node = node;
    segment.serial = serial;
    segment.begin = first;
    segment.end = last;
    segment.text_bytes = length;
    return true;
}

} // namespace

bool describe_selection_hook(void* user, Node& root, StaticSelectionSnapshot& out) {
    out.clear();
    if (user == nullptr) {
        return true;
    }
    const auto& state = *static_cast<const BridgeState*>(user);
    const SelectionRange& range = state.controller.range();
    if (range.start.node == 0) {
        return true; // nothing selected
    }

    if (!state.extent_installed) {
        Node* node = find_node_in(root, range.start.node);
        if (node == nullptr || !live_selection_node(*node, state.selection_serial)) {
            return true; // the selected node died or was rebuilt: serve no stale offsets
        }
        const std::string* text = text_of(*node);
        if (text == nullptr) {
            return true;
        }
        out.caret_node = node->id();
        // Static text paints no blinking caret; report the range's end (the higher byte) as the
        // caret, which is what the decoration's own `caret_byte_offset` carries.
        out.caret = static_cast<std::uint32_t>(std::min(range.end.offset, text->size()));
        out.has_caret = true;
        (void)append_segment(out, node->id(), node->serial(), range.start.offset, range.end.offset,
                             text->size());
        return true;
    }

    if (state.scope.entries.empty() || state.extent_first > state.extent_last ||
        state.extent_last >= state.scope.entries.size()) {
        return true;
    }
    for (std::uint32_t index = state.extent_first; index <= state.extent_last; ++index) {
        const ScopeEntry& entry = state.scope.entries[index];
        Node* node = find_node_in(root, entry.id);
        if (node == nullptr || !live_selection_node(*node, entry.serial)) {
            continue; // dead covered entry: drop its segment, never serve stale text
        }
        const std::string* text = text_of(*node);
        if (text == nullptr) {
            continue;
        }
        const std::size_t begin = index == state.extent_first ? state.extent_begin : 0;
        const std::size_t end = index == state.extent_last ? state.extent_end : text->size();
        if (!append_segment(out, node->id(), entry.serial, begin, end, text->size())) {
            return false; // more segments than the payload can name
        }
        out.caret_node = node->id();
        out.caret = static_cast<std::uint32_t>(
            std::min(index == state.extent_last ? state.extent_end : text->size(), text->size()));
        out.has_caret = true;
    }
    return true;
}

StaticSelectionRange set_selection_hook(void* user, Node& root, NodeId id, std::size_t anchor,
                                        std::size_t focus) {
    auto& state = *static_cast<BridgeState*>(user);
    clear_all_decorations(state, root);
    state.extent_installed = false;
    state.have_press_entry = false;
    state.gesture_pointer = 0;
    state.gesture_live = false;
    state.selection_serial = 0;
    state.controller.clear();

    Node* node = id != 0 ? find_node_in(root, id) : nullptr;
    if (node == nullptr || !live_selection_node(*node, 0)) {
        ++state.selection_epoch;
        return {};
    }
    const std::string* text = text_of(*node);
    if (text == nullptr || text->empty()) {
        ++state.selection_epoch;
        return {};
    }

    SelectionTarget target;
    target.node = node->id();
    target.text = *text;
    target.selectable = true;
    target.user_select = UserSelect::Auto;
    target.caret = std::min(anchor, text->size());
    (void)state.controller.press(target);
    SelectionTarget focus_target = target;
    focus_target.caret = std::min(focus, text->size());
    (void)state.controller.drag(focus_target);
    state.controller.release();

    const SelectionRange& range = state.controller.range();
    const bool readable = range.is_readable() && range.start.node == node->id();
    set_decoration(*node, range.start.offset, range.end.offset, readable);
    state.decorated_id = node->id();
    state.selection_serial = node->serial();
    ++state.selection_epoch;

    StaticSelectionRange plain;
    if (range.start.node != 0 && range.start.node == range.end.node) {
        plain.node = range.start.node;
        plain.begin = range.start.offset;
        plain.end = range.end.offset;
    }
    return plain;
}

std::uint64_t static_selection_epoch(const StaticSelectionBridge& bridge) {
    if (bridge.user == nullptr) {
        return 0;
    }
    return static_cast<const BridgeState*>(bridge.user)->selection_epoch;
}

} // namespace tessera::ui
