// SPDX-License-Identifier: MIT
//
// ADR-143 slice 2: the node pool and the store's compaction, the scenarios of
// layout_retained_compact_tests.cpp (a long list laid out, its rows parked, the survivors spread
// over every chunk) re-based on the new store, plus the node's size budget.

#include "layout_context_fakes.hpp"

#include <vector>

namespace {

using namespace tessera::ui::layout::ctx;
using namespace tessera::ui::layout::ctx::fakes;

// What the retained node (64) and its aux block (320), plus the old engine node (448), cost per
// node today (ADR-143 section 5 item 6); the layout node must stay under the sum.
constexpr std::size_t kTodayBytesPerNode = 448 + 64 + 320;

void node_budget() {
    tessera::testing::out() << "layout_context_pool: sizeof(LayoutNode) = " << sizeof(LayoutNode)
                            << ", sizeof(NodeLayoutCache) = " << sizeof(NodeLayoutCache) << "\n";
    check(sizeof(LayoutNode) <= kTodayBytesPerNode,
          "a layout node is under the old engine node plus retained node");
    check(sizeof(NodeLayoutCache) <= 192, "the cache is three slots and a pointer");
}

void reuse_and_order() {
    LayoutNodePool pool;
    std::vector<LayoutNode*> nodes;
    for (std::size_t i = 0; i < LayoutNodePool::kChunkSlots + 40; ++i) {
        nodes.push_back(pool.acquire());
    }
    check(pool.chunk_count() == 2 && pool.live() == nodes.size(), "two chunks for 168 nodes");
    check(pool.chunk_of(nodes[0]) == 0 && pool.chunk_of(nodes.back()) == 1,
          "chunk_of finds the chunk");
    check(nodes[0]->dirty && nodes[0]->kind == ContextKind::Leaf && nodes[0]->children.empty(),
          "acquire hands out a default node");

    // A hole in chunk 0 is the next slot handed out, not a new one in chunk 1.
    LayoutNode* hole = nodes[5];
    pool.release(hole);
    LayoutNode* reused = pool.acquire();
    check(reused == hole, "the lowest chunk's freed slot is reused first");
    check(pool.chunk_count() == 2, "no new chunk");

    // Nodes keep their address while others come and go.
    const std::uint64_t id = 77;
    reused->id = id;
    for (std::size_t i = 100; i < 110; ++i) {
        pool.release(nodes[i]);
    }
    check(reused->id == id && nodes[0]->id == 0, "pointer-stable storage");
    check(pool.acquire_below(0) == nullptr, "nothing is below chunk 0");
    LayoutNode* below = pool.acquire_below(1);
    check(below != nullptr && pool.chunk_of(below) == 0, "acquire_below stays under the limit");
}

void trimming() {
    LayoutNodePool pool;
    std::vector<LayoutNode*> nodes;
    const std::size_t total = LayoutNodePool::kChunkSlots * 20;
    for (std::size_t i = 0; i < total; ++i) {
        nodes.push_back(pool.acquire());
    }
    for (LayoutNode* node : nodes) {
        pool.release(node);
    }
    check(pool.live() == 0 && pool.chunk_count() == 20, "all free, nothing returned yet");
    pool.trim();
    check(pool.free_slots() >= LayoutNodePool::kRetainFreeSlots &&
              pool.free_slots() < LayoutNodePool::kRetainFreeSlots + LayoutNodePool::kChunkSlots,
          "trim keeps the retained floor and returns whole chunks beyond it");
    check(pool.bytes() >= pool.chunk_count() * LayoutNodePool::kChunkSlots * sizeof(LayoutNode),
          "bytes counts whole chunks");
    pool.drop_empty_tail();
    check(pool.chunk_count() == 0, "an empty pool drops every chunk on request");
    check(pool.acquire() != nullptr && pool.chunk_count() == 1, "and grows again");
}

constexpr std::size_t kRows = 1500;
constexpr std::size_t kKids = 14;

// A tall tree: row r holds kKids leaves, then most rows are parked (their children removed), as
// content-visibility does, leaving one node per row spread over every chunk.
void compaction() {
    LayoutTree tree;
    install(tree);
    LayoutNode* root = make(tree, 1, ContextKind::Block);
    tree.set_root(root);
    for (std::size_t r = 0; r < kRows; ++r) {
        LayoutNode* row = make(tree, 100 + r * 100, ContextKind::Block);
        attach(tree, *root, *row);
        for (std::size_t k = 0; k < kKids; ++k) {
            attach(tree, *row, *make(tree, row->id + 1 + k, ContextKind::Leaf));
        }
    }
    const std::size_t built = tree.node_count();
    const std::size_t chunks_built = tree.pool().chunk_count();
    check(built == 1 + kRows * (1 + kKids), "every node built");

    // Give one surviving leaf a cache entry and a layout to follow through the move.
    LayoutNode* witness_row = tree.find(100 + (kRows - 10) * 100);
    LayoutNode* witness = tree.find(witness_row->id + 3);
    const std::uint64_t witness_id = witness->id;
    witness->layout.size = Size{4.0f, 5.0f};
    witness->cache.store(ContextKey{}, RunMode::PerformLayout,
                         ContextOutput{Size{4.0f, 5.0f}, {}, {}});

    for (std::size_t r = 0; r < kRows; ++r) {
        if (r % 10 != 0 && r != kRows - 10) {
            LayoutNode* row = tree.find(100 + r * 100);
            tree.splice_children(*row, 0, kKids, {});
        }
    }
    const std::size_t live = tree.node_count();
    check(live < built / 4, "most nodes were parked");
    check(tree.pool().chunk_count() == chunks_built,
          "parking alone frees no chunk: nodes sit in every one");

    const std::size_t moved = tree.compact();
    check(moved > 0, "compaction moved nodes");
    const std::size_t minimum =
        (live + LayoutNodePool::kChunkSlots - 1) / LayoutNodePool::kChunkSlots;
    check(tree.pool().chunk_count() <= minimum + 1,
          "the higher chunks emptied out and were returned");
    check(tree.pool().chunk_count() < chunks_built / 3, "far fewer chunks than before");
    check(tree.node_count() == live, "no node was lost");

    // Every link and the id table still agree.
    std::size_t visited = 0;
    bool links_ok = tree.root() != nullptr;
    std::vector<const LayoutNode*> stack{tree.root()};
    while (!stack.empty()) {
        const LayoutNode* node = stack.back();
        stack.pop_back();
        ++visited;
        links_ok = links_ok && tree.find(node->id) == node;
        for (const LayoutNode* child : node->children) {
            links_ok = links_ok && child->parent == node;
            stack.push_back(child);
        }
    }
    check(links_ok, "parent links and the id table follow the moved nodes");
    check(visited == live, "the tree reaches every live node");
    LayoutNode* after = tree.find(witness_id);
    check(after != nullptr && after->layout.size == Size{4.0f, 5.0f} &&
              after->cache.lookup(ContextKey{}, RunMode::PerformLayout) != nullptr,
          "a moved node keeps its layout and its cache");

    // The tree still lays out, and compaction when nothing is sparse does nothing.
    check(tree.compact() == 0, "a compact tree is left alone");
    calls() = CallCounts{};
    const ContextOutput out = compute_child_layout(tree, *tree.root(), perform_fit());
    check(out.size.height > 0.0f && calls().leaf > 0, "layout runs on the compacted tree");
}

// A table lists every row and cell on its own node, so a filter that drops half the rows moves many
// nodes that one long list names. The lists must follow the moves, and the work must stay
// proportional to the lists, not to moves times list length.
void compaction_repoints_lists_once() {
    constexpr std::size_t kTableRows = 1000;
    constexpr std::size_t kCells = 5;
    LayoutTree tree;
    install(tree);
    LayoutNode* table = make(tree, 1, ContextKind::Block);
    tree.set_root(table);
    for (std::size_t r = 0; r < kTableRows; ++r) {
        LayoutNode* row = make(tree, 100 + r * 10, ContextKind::Block);
        attach(tree, *table, *row);
        for (std::size_t c = 0; c < kCells; ++c) {
            attach(tree, *row, *make(tree, row->id + 1 + c, ContextKind::Leaf));
        }
    }
    for (std::size_t r = 1; r < kTableRows; r += 2) {
        tree.destroy_subtree(*tree.find(100 + r * 10));
    }
    // The lists a layout pass would have rebuilt after the edit.
    std::vector<std::uint64_t> listed;
    std::size_t entries = table->children.size();
    for (LayoutNode* row : table->children) {
        table->items.push_back(row);
        listed.push_back(row->id);
        row->line = row->children;
        entries += row->children.size() + row->line.size();
    }
    for (LayoutNode* row : table->children) {
        for (LayoutNode* cell : row->children) {
            table->items.push_back(cell);
            listed.push_back(cell->id);
        }
    }
    entries += table->items.size();

    const std::size_t moved = tree.compact();
    check(moved > kTableRows, "the filter left many nodes to move");
    check(tree.compact_links_visited() <= entries, "each list is walked at most once");

    table = tree.root();
    bool items_ok = table->items.size() == listed.size();
    for (std::size_t i = 0; items_ok && i < listed.size(); ++i) {
        items_ok = table->items[i] == tree.find(listed[i]);
    }
    check(items_ok, "the table's item list names the moved nodes");
    bool rows_ok = true;
    for (const LayoutNode* row : table->children) {
        rows_ok = rows_ok && row == tree.find(row->id) && row->parent == table &&
                  row->line == row->children;
        for (const LayoutNode* cell : row->children) {
            rows_ok = rows_ok && cell == tree.find(cell->id) && cell->parent == row;
        }
    }
    check(rows_ok, "child lists, line lists and parent links agree after the move");
}

} // namespace

int main() {
    node_budget();
    reuse_and_order();
    trimming();
    compaction();
    compaction_repoints_lists_once();
    if (failures() == 0) {
        tessera::testing::out() << "layout_context_pool: ok\n";
    }
    return failures() == 0 ? 0 : 1;
}
