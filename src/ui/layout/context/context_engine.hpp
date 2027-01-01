// SPDX-License-Identifier: MIT
//
// Runs the formatting-context layer over a public `LayoutInput` tree and emits a `LayoutResult`
// (ADR-143 slice 3: flex and leaf contexts, used by the parity harness; slice 7 replaces the
// public `LayoutEngine` implementation with this path).

#pragma once

#include "context/context_counters.hpp"
#include "context/resolved_style.hpp"
#include "context/style_resolve.hpp"
#include "tessera/ui/layout/layout_engine.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tessera::ui::text {
class TextMeasureCache;
}

namespace tessera::ui::layout::ctx {

class LayoutTree;
struct LayoutNode;

// The layout store's footprint, the replacement for the old engine's arena ledger (ADR-143 section
// 5, item 6): live nodes now, the most that were ever live, and the bytes of one node record.
struct LayoutStoreStats {
    std::size_t live_nodes = 0;
    std::size_t peak_live_nodes = 0;
    std::size_t node_bytes = 0;
};

// Lays `root` out like `LayoutEngine::layout` (root page rules, fractional boxes, text-fit fact),
// using `cache` for text measurement. A fresh layout tree is built per call.
[[nodiscard]] LayoutResult layout_with_contexts(const LayoutInput& root,
                                                const LayoutViewport& viewport,
                                                text::TextMeasureCache& cache);

// The retained context engine (ADR-143 slice 3): one `LayoutTree` reused across `layout_update`
// calls. `layout` starts from scratch; `layout_subtree` lays a subtree out in isolation.
class ContextEngine {
public:
    explicit ContextEngine(text::TextMeasureCache& cache);
    ~ContextEngine();
    ContextEngine(const ContextEngine&) = delete;
    ContextEngine& operator=(const ContextEngine&) = delete;

    [[nodiscard]] LayoutResult layout(const LayoutInput& root, const LayoutViewport& viewport);
    void layout_update(LayoutResult& result, const LayoutInput& root,
                       const LayoutViewport& viewport);
    [[nodiscard]] LayoutResult layout_subtree(const LayoutInput& root, std::uint64_t id,
                                              const LayoutViewport& viewport);

    [[nodiscard]] ContextCounters& counters() noexcept;
    [[nodiscard]] const ContextCounters& counters() const noexcept;
    [[nodiscard]] LayoutStoreStats stats() const;

private:
    void reset_tree();
    void sync_and_lay_out(LayoutResult& result, const LayoutInput& root,
                          const LayoutViewport& viewport);

    std::unique_ptr<LayoutTree> tree_;
    text::TextMeasureCache* cache_ = nullptr;
    std::uint32_t pass_ = 0;
    // The token of the last result this engine wrote. A caller handing back that result (token
    // equal) is the base an incremental update may patch; anything else is a whole new result.
    std::uint64_t next_token_ = 1;
    std::uint64_t last_token_ = 0;
    std::size_t peak_nodes_ = 0;
    // The text cache generation the stored per-node text-fit facts were computed at; a new
    // generation (an eviction, a font change) makes every fact stale.
    std::uint64_t fit_generation_ = 0;
    // The viewport of the last pass: a changed viewport, like the first pass, forbids the
    // signature skip (a reused signature would be stamped against the old viewport).
    LayoutViewport last_viewport_;
    bool primed_ = false;
    // The box lists are rebuilt each pass and then swapped into the caller's result, so a steady
    // frame reuses both buffers instead of allocating.
    std::vector<LayoutBox> boxes_scratch_;
    std::vector<std::uint32_t> subtree_scratch_;
    // The previous box list sorted by id, for the incremental patch across a structural change:
    // boxes are matched by id instead of position, so an insert, a remove or a reorder lists
    // exactly the boxes whose values moved (ADR-089).
    std::vector<std::pair<std::uint64_t, std::uint32_t>> old_order_scratch_;
    // The sync's child lists, as one stack the recursion pushes onto and pops (SyncScope): a
    // structural pass reconciles a 4 000-child list without allocating its pointer array.
    std::vector<LayoutNode*> sync_children_scratch_;
    // One `ResolvedStyle` per layout digest the store has seen (a digest always names the same
    // projection), so the sync's cold/restyle walk resolves once per distinct computed style
    // instead of once per node. Cleared when the store is rebuilt.
    std::unordered_map<std::uint64_t, HeldStyle> style_memo_;
};

} // namespace tessera::ui::layout::ctx
