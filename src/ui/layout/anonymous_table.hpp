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

namespace tessera::ui::layout::detail {

// Ids of anonymous wrappers carry this bit (a scene node id never does) on top of the id of the
// first wrapped child, so the retained tree keeps one stable node per wrapper.
inline constexpr std::uint64_t kAnonymousTableBit = std::uint64_t{1} << 63;

// True when some node of the tree has a child that needs an anonymous table wrapper.
[[nodiscard]] bool has_stray_table_part(const LayoutInput& root);

// A copy of `root` with every run of stray table parts wrapped in an anonymous table.
[[nodiscard]] LayoutInput wrap_stray_table_parts(const LayoutInput& root);

// Removes the boxes of anonymous wrappers.
void drop_anonymous_boxes(LayoutResult& result);

} // namespace tessera::ui::layout::detail
