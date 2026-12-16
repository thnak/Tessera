// SPDX-License-Identifier: MIT
//
// Pointer-stable storage for `LayoutNode` (ADR-143 section 3.6, the `RetainedNodePool` idea): nodes
// live in fixed chunks, a released slot is reused by the next acquire, and acquiring always takes a
// slot from the lowest chunk with room. That last rule is what makes compaction work: when rows
// were parked and their nodes released, the survivors of the highest chunks are moved into holes
// of lower chunks (`LayoutTree::compact`) and the emptied chunks go back to the system.
//
// There is no per-node header: a node's chunk is found by its address.

#pragma once

#include "context/layout_node.hpp"

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

namespace tessera::ui::layout::ctx {

class LayoutNodePool {
public:
    static constexpr std::size_t kChunkSlots = 128;
    // Free slots kept without question; above that, a quarter of the live count (as the retained
    // pool does). `trim` gives the surplus whole chunks back.
    static constexpr std::size_t kRetainFreeSlots = 1024;

    LayoutNodePool();
    ~LayoutNodePool();
    LayoutNodePool(const LayoutNodePool&) = delete;
    LayoutNodePool& operator=(const LayoutNodePool&) = delete;

    // A default node, in the lowest chunk with a free slot.
    [[nodiscard]] LayoutNode* acquire();
    // A default node in a chunk below `chunk`, or null when none of them has room.
    [[nodiscard]] LayoutNode* acquire_below(std::size_t chunk);
    // Destroys `node` and frees its slot.
    void release(LayoutNode* node) noexcept;

    // Frees trailing empty chunks beyond what the live count justifies / all trailing empty chunks.
    void trim();
    void drop_empty_tail();

    // The next live node of `chunk` at or after slot `cursor` (advanced past it), or null.
    [[nodiscard]] LayoutNode* next_live(std::size_t chunk, std::size_t& cursor) noexcept;

    [[nodiscard]] std::size_t live() const noexcept {
        return live_;
    }
    [[nodiscard]] std::size_t chunk_count() const noexcept {
        return chunks_.size();
    }
    [[nodiscard]] std::size_t free_slots() const noexcept {
        return chunks_.size() * kChunkSlots - live_;
    }
    [[nodiscard]] std::size_t live_in_chunk(std::size_t chunk) const noexcept;
    [[nodiscard]] std::size_t free_below(std::size_t chunk) const noexcept;
    // Which chunk holds `node`.
    [[nodiscard]] std::size_t chunk_of(const LayoutNode* node) const noexcept;
    [[nodiscard]] std::size_t bytes() const noexcept;

private:
    struct Chunk;
    [[nodiscard]] LayoutNode* take(std::size_t chunk);
    void rebuild_index();
    void pop_chunk();

    std::vector<std::unique_ptr<Chunk>> chunks_;
    // (address of the chunk's first slot, chunk index), sorted by address.
    std::vector<std::pair<std::uintptr_t, std::size_t>> index_;
    std::size_t live_ = 0;
    // No chunk below this index has a free slot.
    std::size_t room_hint_ = 0;
};

} // namespace tessera::ui::layout::ctx
