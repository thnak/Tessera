// SPDX-License-Identifier: MIT
//
// Per-node byte ledger: prints `name=value` for the size of every structure a scene node owns,
// so the ledger in docs/design/node-footprint.md can be regenerated and a growth shows up as a
// diff. The guibench scene's live heap by owner comes from tools/bench/linux_heap; this probe is
// the static half: sizeof and alignment of each per-node record, and the per-slot cost of the
// slot-indexed side tables. Deterministic (no clock, no allocation counting); the CTest entry only
// checks that it runs and that the hot records stay within their cache-line budget.
//
// Two kinds of row carry a ceiling (docs/design/node-cache-line-groups.md):
//
// * `group` - a record that must be one cache line (64 bytes) or less. Every per-node record the
//   scene owns is split into such groups by access pattern; the compile-time half of the same rule
//   is `TESSERA_CACHE_LINE_GROUP` (tessera/detail/cache_line.hpp), asserted where the type is
//   defined. A group over 64 fails the probe, whatever its history.
// * `over_line` - a record that is still larger than a line, listed with the size it has now as its
//   ceiling, so it cannot grow while it waits for its split. Lower a ceiling when a record shrinks,
//   delete the row when it reaches 64 and make it a `group`; never raise one.
//
// The `node_*` rows at the end add the per-node total (issue #1581, docs/design/node-footprint.md
// section 8): the fixed bytes one node owns across every owner, with a ceiling on the sum so it
// cannot grow silently.
//
// Usage: node_ledger_probe
// Exit codes: 0 measured, 1 a budgeted record grew or a group is over a line.

#include "layout_retained.hpp"
#include "tessera/detail/cache_line.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/paint/paint_cache_signature.hpp"
#include "tessera/ui/paint/subtree_paint_cache.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_parts.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/selector/selector_match.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"
#include "tessera/ui/style/stylesheet/slot_table.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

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

// A per-node record that must be one cache line or less. The ceiling is the line, not the size it
// had when the row was written.
void group(const char* name, std::size_t value, std::size_t align = 1) {
    row(name, value);
    if (value > ::tessera::detail::kRecordCeiling || align > ::tessera::detail::kCacheLine) {
        std::fprintf(stderr,
                     "node_ledger: group %s is %zu bytes (alignment %zu): over one %zu-byte line\n",
                     name, value, align, ::tessera::detail::kRecordCeiling);
        g_within_budget = false;
    }
}

// A record that is still over a line: the ceiling is what it measures today.
void over_line(const char* name, std::size_t value, std::size_t ceiling) {
    row(name, value);
    if (value <= ::tessera::detail::kRecordCeiling) {
        std::fprintf(stderr, "node_ledger: %s is now %zu bytes: make it a group row\n", name,
                     value);
        g_within_budget = false;
    } else if (value > ceiling) {
        std::fprintf(stderr, "node_ledger: %s is %zu bytes, over its %zu-byte ceiling\n", name,
                     value, ceiling);
        g_within_budget = false;
    }
}

#define GROUP(T) group(#T, sizeof(T), alignof(T))

// The per-node total (issue #1581): the fixed bytes one scene node owns across every owner, split
// by who owns them. "Every node" is what a parked (dormant, ADR-087) node still holds; "realized
// only" is what exists while the node is laid out and drawn (the Yoga node and the retained layout
// node are freed when a subtree parks). The heap half of the ledger, the bytes behind pointers that
// are not part of a record (child tables, text, caches), is a live-heap measurement, not a sizeof:
// docs/design/node-footprint.md section 6. Lowering a ceiling is welcome; raising one needs the
// owner's decision.
constexpr std::size_t kEveryNodeCeiling = 314;
constexpr std::size_t kRealizedCeiling = 832;
constexpr std::size_t kSlotTablePerSlot = sizeof(const ui::Node*)              // nodes_
                                          + sizeof(std::size_t)                // parent_
                                          + sizeof(std::uint32_t)              // serial_
                                          + sizeof(std::uint8_t)               // live_
                                          + sizeof(std::vector<std::uint32_t>) // children_ handle
                                          + sizeof(std::uint32_t)              // mark_
                                          + sizeof(std::uint32_t); // its entry in the parent's list

void node_total() {
    const std::size_t scene = sizeof(ui::Node) + ui::NodeParts::kSlotBytes;
    const std::size_t style_tree =
        sizeof(style::StyleNode) + sizeof(style::ComputedStyle) + 1 + kSlotTablePerSlot;
    const std::size_t read_model = sizeof(ui::layout::LayoutBox) + sizeof(std::uint32_t);
    const std::size_t realized_only = facebook::yoga::detail::kNodeBytes +
                                      sizeof(detail::RetainedNode) + sizeof(detail::RetainedAux);
    row("node_scene_fixed", scene);
    row("node_style_tree_fixed", style_tree);
    row("node_read_model_fixed", read_model);
    row("node_layout_realized_only", realized_only);
    row("node_lazy_slot", ui::NodeParts::kSlotBytes);
    budgeted("node_fixed_every_node", scene + style_tree + read_model, kEveryNodeCeiling);
    budgeted("node_fixed_realized_extra", realized_only, kRealizedCeiling);
    budgeted("node_fixed_realized_total", scene + style_tree + read_model + realized_only,
             kEveryNodeCeiling + kRealizedCeiling);
}

} // namespace

int main() {
    // The groups: each one cache line or less (section 3 of the note).
    GROUP(ui::Node);
    GROUP(ui::NodeIdentity);
    GROUP(ui::NodeDecor);
    GROUP(ui::NodePlacement);
    GROUP(ui::NodeScroll);
    GROUP(ui::NodeScrollFx);
    GROUP(ui::NodeMetadata);
    GROUP(ui::PaintData);
    GROUP(ui::PaintDataTextBlock);
    GROUP(detail::RetainedNode);
    GROUP(detail::RetainedWalk);
    GROUP(detail::RetainedBox);
    GROUP(detail::RetainedText);
    GROUP(detail::RetainedStyle);
    GROUP(detail::RetainedLists);
    GROUP(facebook::yoga::NodeHotGroup);
    GROUP(facebook::yoga::NodeFlexGroup);
    GROUP(facebook::yoga::NodeEdgesGroup);
    GROUP(facebook::yoga::NodeRareGroup);
    GROUP(facebook::yoga::NodeBoxGroup);
    GROUP(facebook::yoga::NodeCacheGroup);
    GROUP(facebook::yoga::NodeConfigGroup);
    GROUP(style::StyleNode);
    GROUP(style::StyleLinks);
    GROUP(style::ComputedStyle);
    GROUP(ui::layout::LayoutBox);

    // Budgets that are tighter than the line (history in the design note): lower, never raise.
    budgeted("node", sizeof(ui::Node), 64);
    budgeted("paint_data", sizeof(ui::PaintData), 56);
    budgeted("retained_node", sizeof(detail::RetainedNode), 64);
    budgeted("style_node", sizeof(style::StyleNode), 64);
    // The Yoga node is the hot group at the node address and six more at fixed distances (patch
    // 16).
    budgeted("yoga_node", sizeof(facebook::yoga::Node), 64);
    budgeted("yoga_node_total", facebook::yoga::detail::kNodeBytes, 448);
    row("retained_slot", sizeof(detail::RetainedNode) + sizeof(detail::RetainedAux));
    row("scene_style_memo_bytes", sizeof(style::ComputedStyle) + 1);

    // Still over a line, each with the ceiling it has now (section 4 of the note).
    over_line("retained_aux", sizeof(detail::RetainedAux), 320);
    over_line("paint_data_rare_block", sizeof(ui::PaintDataRareBlock), 144);
    over_line("paint_image_style", sizeof(ui::PaintImageStyle), 72);
    over_line("text_decoration", sizeof(ui::TextDecoration), 128);
    over_line("linear_gradient", sizeof(ui::LinearGradient), 192);
    over_line("paint_cache_signature", sizeof(ui::paint::PaintCacheSignature), 272);
    over_line("subtree_record", sizeof(ui::paint::SubtreeRecord), 176);
    over_line("slot_table", sizeof(style::SlotTable), 232);

    node_total();

    return g_within_budget ? 0 : 1;
}
