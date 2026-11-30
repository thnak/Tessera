// SPDX-License-Identifier: MIT
//
// The anonymous table wrapper (CSS 2.1 17.2.1, docs/design/table-layout.md section 5). A
// `display: table-*` box in a block container is not inside a table; CSS wraps each run of such
// siblings in an anonymous `table`. The wrapper is a layout-only node: this pass inserts it into a
// copy of the `LayoutInput` tree before any layout path (cold, retained, scheduled) sees it, and
// the box list drops its box afterwards, so the result stays one box per scene node in tree order.

#pragma once

#include "tessera/ui/layout/layout_engine.hpp"

#include <cstdint>
#include <vector>

namespace tessera::ui::layout::detail {

// The id of the anonymous wrapper that starts at the child `first_child_id`: a mix of that id, so
// it is stable across passes (the retained tree keeps one node per wrapper) and, scene ids being
// hashes that use all 64 bits, no bit can mark it. The caller keeps the ids it made.
[[nodiscard]] std::uint64_t anonymous_table_id(std::uint64_t first_child_id);

// What a node's own `display` makes it for the wrapper pass: a block container that wraps stray
// table parts, and/or a `table-*` part. One style lookup answers both.
struct TableRole {
    bool wraps = false;
    bool part = false;
};
[[nodiscard]] TableRole table_role(const LayoutInput& input);

// Two low bits of `LayoutInput::subtree_signature`, set by `LayoutSignatureBuilder::leave`: the
// subtree holds a stray table part (what `has_stray_table_part` answers), and the node is itself a
// `table-*` part (what its parent needs to know). A signature is only compared for equality, so
// the hash loses two bits and nothing else.
inline constexpr std::uint64_t kSignatureStrayBit = 1;
inline constexpr std::uint64_t kSignaturePartBit = 2;

// True when some node of the tree has a child that needs an anonymous table wrapper. A tree whose
// root carries a builder-made `subtree_signature` answers from its stray bit without a walk.
[[nodiscard]] bool has_stray_table_part(const LayoutInput& root);

// A copy of `root` with every run of stray table parts wrapped in an anonymous table; the wrappers'
// ids are appended to `anonymous`.
[[nodiscard]] LayoutInput wrap_stray_table_parts(const LayoutInput& root,
                                                 std::vector<std::uint64_t>& anonymous);

// Removes the boxes of the wrappers `wrap_stray_table_parts` made.
void drop_anonymous_boxes(LayoutResult& result, std::vector<std::uint64_t> anonymous);

} // namespace tessera::ui::layout::detail
