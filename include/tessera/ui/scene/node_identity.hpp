// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/detail/cache_line.hpp"
#include "tessera/foundation/value/name_ids.hpp"
#include "tessera/rendering/gpu/blend_mode.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/scene/aria_key.hpp"
#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/node_metadata.hpp"
#include "tessera/ui/scene/node_paint_extent.hpp"
#include "tessera/ui/scene/node_types.hpp"
#include "tessera/ui/style/layout/touch_action.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

// The two always-or-often-needed slots of a node's parts block (node_parts.hpp), each exactly one
// 64-byte cache line.
//
//   `NodeIdentity` (slot 0, every node): the id, the borrowed element id and class, the cached
//   subtree paint box, the serial, the element kind, the selector pseudo state and the mask of
//   which later slots exist. These are what the style, paint-cull and lookup passes read at a
//   node, so one line holds all of them.
//   `NodeDecor` (only after a first write): the role, automation id, item key, tab index and the
//   paint outsets. Most nodes set none of them, so a node that never does pays no line for them.
//
// The types own storage and the rules of their values. `Node` owns the frame policy - which dirty
// domain a change raises - exactly as it did when these members were inline.
namespace tessera::ui {

// Element metadata is borrowed (docs/design/scene-graph.md section 5), so a cap only shortens the
// view; it never copies or allocates.
[[nodiscard]] inline std::string_view bounded_text(std::string_view text, std::size_t max_bytes) {
    return text.substr(0, std::min(text.size(), max_bytes));
}

class NodeNames {
public:
    // The id is a symbol (ADR-086 slice 4): selector capture copies four bytes instead of interning
    // text, and the node no longer borrows the caller's storage for it. The table is append-only,
    // so a node that takes many distinct ids grows it; ids are meant to be few and stable.
    [[nodiscard]] style::Symbol element_id_symbol() const {
        return element_id_;
    }
    // Out of line with the other text overloads: they read the process-wide tables, and this
    // header is on every node's include path (symbol.hpp holds locks and containers).
    [[nodiscard]] std::string_view element_id() const;
    // `id` and `className` are selector inputs: setting or clearing them re-resolves the node.
    Dirty set_element_id(std::string_view id);
    // A symbol the generator wrote as a constant (static_names.hpp).
    Dirty set_element_id(style::Symbol id) {
        if (id == element_id_) {
            return Dirty::Clean;
        }
        element_id_ = id;
        return Dirty::Style;
    }
    Dirty clear_element_id() {
        if (element_id_ == style::Symbol::None) {
            return Dirty::Clean;
        }
        element_id_ = style::Symbol::None;
        return Dirty::Style;
    }

    // The class attribute is an interned list (ADR-086 slice 4): the node holds a four-byte handle,
    // and the tokens were split into symbols once, when this exact text was first seen.
    [[nodiscard]] style::ClassList class_list() const {
        return class_list_;
    }
    [[nodiscard]] std::string_view class_name() const;
    Dirty set_class_name(std::string_view class_name);
    // A handle the generator wrote as a constant (static_names.hpp): no text, no table, no hash.
    Dirty set_class_name(style::ClassList list) {
        if (list == class_list_) {
            return Dirty::Clean;
        }
        class_list_ = list;
        return Dirty::Style;
    }
    Dirty clear_class_name() {
        if (class_list_ == style::ClassList::None) {
            return Dirty::Clean;
        }
        class_list_ = style::ClassList::None;
        return Dirty::Style;
    }

private:
    style::ClassList class_list_ = style::ClassList::None;
    style::Symbol element_id_ = style::Symbol::None;
};

struct NodeIdentity {
    NodeId id = 0;
    NodeNames names;
    // CSS `touch-action`, resolved to the direction mask the input pump intersects up the ancestor
    // chain (stylesheet-v1 section 11). The property is not inherited: each node stores its own
    // computed value and the pump walks the chain, so an ancestor's restriction applies while a
    // descendant keeps `auto`. Placed in the four padding bytes before `box`, so the identity slot
    // stays 40 bytes.
    style::TouchAction touch_action = style::kTouchActionAuto;
    NodeSubtreeBox box;
    std::uint32_t serial = 0;
    ElementKind kind;
    style::PseudoState pseudo_state = style::PseudoState::None;
    // Bit i set: slot i after this one exists (`NodeParts::Slot`).
    std::uint8_t slots = 0;
    // The height of this node's subtree: levels below this node to its deepest descendant
    // (0 for a leaf), so `add_child` can refuse an insertion that would cross `kMaxSceneDepth`
    // without walking the added subtree (a virtual list reattaches whole subtrees on every
    // reconcile - see `Node::subtree_height`). Exact for every height up to the cap; a detached
    // chain deeper than the cap saturates at `kMaxSceneDepth` (the insertion check then refuses
    // it under any parent, which is all the value is ever asked). Insertion raises it up the
    // ancestor chain while a sibling subtree is taller, and removal recomputes it from the
    // remaining children (see `Node::refresh_subtree_height`). Two bytes in the tail padding, so
    // the slot stays 48 bytes.
    std::uint16_t subtree_height = 0;
    // The used content-box size from the last committed layout (`apply_layout`), in logical px:
    // the border box inset by padding and border. Written only by the layout apply step and read
    // by intrinsic-size interpolation (issue #1313); it is a layout fact like `text_fits_box`, so
    // a write marks no dirty domain. In the identity line's spare bytes, so it costs no allocation.
    float used_content_width = 0.0f;
    float used_content_height = 0.0f;
    // Where the content box starts inside the border box (padding plus border on the left and
    // top), from the same layout.
    float used_content_left = 0.0f;
    float used_content_top = 0.0f;
};

// A slot never exceeds one line. The element id and the class list became four-byte handles
// (ADR-086 slice 4), `touch_action` fits in the padding that alignment already left, and the
// used content box fills the rest of the line, so the slot is 64 bytes on a 64-bit target. The
// block places every slot at a multiple of 64 bytes regardless of its size, so the bytes cost
// nothing and the rest of the layout is unchanged.
static_assert(sizeof(NodeIdentity) <= 64, "the identity slot fits one cache line");
#if INTPTR_MAX == INT64_MAX
static_assert(sizeof(NodeIdentity) == 64, "the identity slot is exactly one cache line");
#endif

struct NodeDecor {
    std::uint64_t automation_id = 0;
    std::uint64_t item_key = 0;
    // The authored role text stays borrowed (attribute selectors and `role()` read it exactly as
    // written); `role_kind` is the parsed ARIA role, computed once by `set_role` so passes read an
    // enum instead of comparing strings (ADR-086 slice 86d).
    std::string_view role;
    AriaRole role_kind = AriaRole::Generic;
    NodePaintOutsets paint;
    std::int16_t tab_index = 0; // sequential focus order key (HTML's range is +-32767)
    // `mix-blend-mode` state (Compositing 1 section 5), in the six padding bytes after
    // `tab_index` (the slot is exactly 64 bytes either way): the node's own resolved mode and the
    // derived blend-subtree flag damage pruning reads. `NodeHints` has no free bit and
    // `NodePaintOutsets`/`NodeInputPolicy` no spare byte, so both live here, apart from the
    // paint scalars they sit beside.
    rendering::gpu::LayerBlendMode blend_mode = rendering::gpu::LayerBlendMode::Normal;
    bool blend_subtree : 1 = false;
    // The painted text is a secret (decisions/ADR-164): tree dumps mask it. Shares the byte of
    // `blend_subtree`: the slot has none left.
    bool secret_text : 1 = false;

    bool set_blend_mode(rendering::gpu::LayerBlendMode mode) noexcept {
        const bool changed = blend_mode != mode;
        blend_mode = mode;
        return changed;
    }
    void set_blend_subtree_flag(bool on) noexcept {
        blend_subtree = on;
    }
};

static_assert(sizeof(NodeDecor) <= 64, "the decor slot fits one cache line");
#if INTPTR_MAX == INT64_MAX
static_assert(sizeof(NodeDecor) == 64, "the decor slot is exactly one cache line");
#endif

TESSERA_CACHE_LINE_GROUP(NodeIdentity);
TESSERA_CACHE_LINE_GROUP(NodeDecor);

} // namespace tessera::ui
