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

// True when some node of the tree has a child that needs an anonymous table wrapper.
[[nodiscard]] bool has_stray_table_part(const LayoutInput& root);

// A copy of `root` with every run of stray table parts wrapped in an anonymous table; the wrappers'
// ids are appended to `anonymous`.
[[nodiscard]] LayoutInput wrap_stray_table_parts(const LayoutInput& root,
                                                 std::vector<std::uint64_t>& anonymous);

// Removes the boxes of the wrappers `wrap_stray_table_parts` made.
void drop_anonymous_boxes(LayoutResult& result, std::vector<std::uint64_t> anonymous);

} // namespace tessera::ui::layout::detail
