// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

// The value vocabulary of `ui::Node`: its id type and the small enums and records its setters take.
// They live apart from the class (docs/architecture/god-type-audit-v1.md section 3.1) so a header
// or translation unit that only names a `UserSelect`, a `ScrollBehavior` or a `NodeId` does not
// pull the whole node declaration, and so adding an enumerator here recompiles the files that read
// it instead of every includer of `node.hpp`. `Node` re-exports each name (`Node::PaintOutsets`,
// `Node::FocusGroup`), which generated code and tests spell.
//
// Nothing here adds a member to `Node`; the layout and `kNodeSizeBudget` are unaffected.
namespace tessera::ui {

using NodeId = std::uint64_t;

// The deepest scene a retained tree may grow (docs/design/scene-graph.md section 5). Whole-scene
// passes recurse one C++ frame per level - paint, dirty collect/clear, layout apply, hit testing,
// focus collection - so an uncapped tree is a stack-overflow hazard for exactly the inputs a
// hostile or runaway generator produces (issue #1487 hardened teardown; this bounds the tree at
// insertion instead). 512 matches the style tree's walk budget (`kMaxStyleTreeDepth`), is far past
// real component nesting (tens of levels; virtual lists are flat), and is well inside an 8 MB
// stack at a few hundred bytes a frame. `add_child`/`insert_child` refuse an insertion that would
// cross it; see `Node::subtree_height` in node.hpp.
inline constexpr std::uint32_t kMaxSceneDepth = 512;

// Text-selection policy from `user-select` (stylesheet-v1 section 11, issue #247). `None` blocks
// starting a selection at this node, `Text` allows it, and `Auto` keeps the default (static text is
// selectable). The property is inherited, so each node stores its computed value and one explicit
// `auto`/`text` anywhere in a `none` subtree re-enables selection there.
enum class UserSelect : std::uint8_t {
    Auto,
    None,
    Text,
    // `all`: a press selects the whole element's text instead of placing a caret (stylesheet-v1
    // section 11, issue #279).
    All,
    // `contain`: the element declares a selection scope (issue #1326 slice 3b). A plain press
    // behaves like `text` - the value is selectable, so `text_selection_allowed()` stays true -
    // and the scope only shows in what Ctrl+A selects and, from slice 3c, in how a drag is
    // confined. The property is inherited, so descendants of a contain element store Contain too;
    // the scope root for a node is the TOP of the contiguous Contain run above it (see
    // `selection_scope_root` in static_selection.hpp), the element whose specified value is
    // contain because its parent is not Contain.
    Contain,
};

// Scroll runtime style inputs (docs/specs/stylesheet-v1.md section 11 and
// docs/specs/scroll-and-gestures-v1.md section 4). The values mirror the CSS keywords the registry
// accepts; the scene stores the resolved enum so the scroll controller and paint never parse CSS.
// `overscroll-effect` uses the names of docs/specs/animation-v1.md section 7 and has no `auto`
// keyword: `Platform` is the initial request the HAL profile resolves.
//
// `Node` packs the three values and the two scrollable-axis bits into one byte, and that byte is
// what lets the ten scroll floats fit inside `kNodeSizeBudget`, so the packing stays on `Node`.
enum class ScrollBehavior : std::uint8_t {
    Auto,
    Smooth,
};
enum class OverscrollBehavior : std::uint8_t {
    Auto,
    Contain,
    None,
};
enum class OverscrollEffect : std::uint8_t {
    None,
    Glow,
    Stretch,
    Bounce,
    Platform,
};
// CSS Scroll Anchoring 1 (`overflow-anchor`, issue #1861): `Auto` keeps the content in the
// scrollport visually stable when content above it changes size; `None` opts the container out.
// One bit in `NodeScroll`'s padding, not the packed style byte, which is already full.
enum class OverflowAnchor : std::uint8_t {
    Auto,
    None,
};

// JSX `focusTrap` and `focusGroup` (issue #236): a `focus_group` node is a roving-focus group whose
// focusable descendants form one Tab stop. `Grid` (ADR-109) is the two-dimensional roving of the
// WAI-ARIA grid pattern: the items are grouped into rows (by the nearest ancestor with role
// "row"), Left and Right move within a row, Up and Down keep the column, and nothing wraps.
enum class FocusGroup : std::uint8_t { None, Horizontal, Vertical, Both, Grid };

// How far a node paints beyond its border box (CSS box-shadow reach), in box-local px. Damage uses
// it so a node's old and new pixels, including its shadow, are redrawn. Negative and non-finite
// values count as 0.
struct PaintOutsets {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    // True when an outer shadow has a blur radius: the one effect adaptive quality can reduce
    // (performance.md section 6.1). Sharp shadows reach outward too but have nothing to reduce.
    bool blurred = false;
};

} // namespace tessera::ui
