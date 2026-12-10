// SPDX-License-Identifier: MIT
//
// Per-node byte ledger: prints `name=value` for the size of every structure a scene node owns,
// so the ledger in docs/design/node-footprint.md can be regenerated and a growth shows up as a
// diff. The guibench scene's live heap by owner comes from tools/bench/linux_heap; this probe is
// the static half: sizeof and alignment of each per-node record, and the per-slot cost of the
// slot-indexed side tables. Deterministic (no clock, no allocation counting); the CTest entry only
// checks that it runs and that the hot records stay within their cache-line budget.
//
// Usage: node_ledger_probe
// Exit codes: 0 measured, 1 a budgeted record grew.

#include "layout_retained.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_parts.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/cascade.hpp"
#include "tessera/ui/style/scene_style.hpp"
#include "tessera/ui/style/selector_match.hpp"
#include "tessera/ui/style/slot_table.hpp"

#include <cstddef>
#include <cstdio>

#include <yoga/node/Node.h>

namespace {

namespace ui = tessera::ui;
namespace style = tessera::ui::style;
namespace detail = tessera::ui::layout::detail;

bool g_within_budget = true;

void row(const char* name, std::size_t value) {
    std::printf("%s=%zu\n", name, value);
}

// A record with a ceiling: printed like a row, and the probe fails when it grew past the ceiling.
// The ceilings are the sizes measured when the ledger was written (docs/design/node-footprint.md);
// lower one when a record shrinks, never raise one.
void budgeted(const char* name, std::size_t value, std::size_t ceiling) {
    row(name, value);
    if (value > ceiling) {
        std::fprintf(stderr, "node_ledger: %s is %zu bytes, over its %zu-byte budget\n", name,
                     value, ceiling);
        g_within_budget = false;
    }
}

} // namespace

int main() {
    budgeted("node", sizeof(ui::Node), 64);
    row("node_identity", sizeof(ui::NodeIdentity));
    row("node_decor", sizeof(ui::NodeDecor));
    row("node_placement", sizeof(ui::NodePlacement));
    row("node_scroll", sizeof(ui::NodeScroll));
    row("node_scroll_fx", sizeof(ui::NodeScrollFx));
    row("node_metadata", sizeof(ui::NodeMetadata));
    budgeted("paint_data", sizeof(ui::PaintData), 56);
    row("paint_data_text_block", sizeof(ui::PaintDataTextBlock));

    budgeted("yoga_node", sizeof(facebook::yoga::Node), 416);

    budgeted("retained_node", sizeof(detail::RetainedNode), 64);
    budgeted("retained_aux", sizeof(detail::RetainedAux), 320);
    row("retained_walk", sizeof(detail::RetainedWalk));
    row("retained_box", sizeof(detail::RetainedBox));
    row("retained_text", sizeof(detail::RetainedText));
    row("retained_style", sizeof(detail::RetainedStyle));
    row("retained_lists", sizeof(detail::RetainedLists));
    row("retained_slot", sizeof(detail::RetainedNode) + sizeof(detail::RetainedAux));

    budgeted("style_node", sizeof(style::StyleNode), 64);
    row("style_links", sizeof(style::StyleLinks));
    row("computed_style", sizeof(style::ComputedStyle));
    row("layout_box", sizeof(ui::layout::LayoutBox));
    row("scene_style_memo_bytes", sizeof(style::ComputedStyle) + 1);

    return g_within_budget ? 0 : 1;
}
