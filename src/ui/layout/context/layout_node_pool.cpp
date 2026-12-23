// SPDX-License-Identifier: MIT

#include "context/layout_node_pool.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <memory>
#include <new>
#include <vector>

namespace tessera::ui::layout::ctx {

namespace {

struct alignas(LayoutNode) Slot {
    std::byte bytes[sizeof(LayoutNode)];
};

} // namespace

struct LayoutNodePool::Chunk {
    std::unique_ptr<Slot[]> slots = std::make_unique_for_overwrite<Slot[]>(kChunkSlots);
    std::array<std::uint8_t, kChunkSlots> used{};
    // Free slot indexes, used as a stack. Filled so the first acquires take slots 0, 1, 2 ...
    std::vector<std::uint16_t> free;
    std::size_t live = 0;

    Chunk() {
        free.reserve(kChunkSlots);
        for (std::size_t i = kChunkSlots; i > 0; --i) {
            free.push_back(static_cast<std::uint16_t>(i - 1));
        }
    }
    [[nodiscard]] LayoutNode* node_at(std::size_t slot) noexcept {
        return std::launder(reinterpret_cast<LayoutNode*>(slots[slot].bytes));
    }
    [[nodiscard]] std::uintptr_t base() const noexcept {
        return reinterpret_cast<std::uintptr_t>(slots.get());
    }
};

LayoutNodePool::LayoutNodePool() = default;

LayoutNodePool::~LayoutNodePool() {
    for (const auto& chunk : chunks_) {
        for (std::size_t i = 0; i < kChunkSlots; ++i) {
            if (chunk->used[i] != 0) {
                chunk->node_at(i)->~LayoutNode();
            }
        }
    }
}

LayoutNode* LayoutNodePool::take(std::size_t chunk_index) {
    Chunk& chunk = *chunks_[chunk_index];
    const std::size_t slot = chunk.free.back();
    chunk.free.pop_back();
    chunk.used[slot] = 1;
    ++chunk.live;
    ++live_;
    return new (chunk.slots[slot].bytes) LayoutNode();
}

LayoutNode* LayoutNodePool::acquire() {
    for (; room_hint_ < chunks_.size(); ++room_hint_) {
        if (!chunks_[room_hint_]->free.empty()) {
            return take(room_hint_);
        }
    }
    chunks_.push_back(std::make_unique<Chunk>());
    rebuild_index();
    room_hint_ = chunks_.size() - 1;
    return take(room_hint_);
}

LayoutNode* LayoutNodePool::acquire_below(std::size_t chunk) {
    const std::size_t limit = std::min(chunk, chunks_.size());
    for (std::size_t i = room_hint_; i < limit; ++i) {
        if (!chunks_[i]->free.empty()) {
            return take(i);
        }
    }
    return nullptr;
}

void LayoutNodePool::release(LayoutNode* node) noexcept {
    const std::size_t chunk_index = chunk_of(node);
    Chunk& chunk = *chunks_[chunk_index];
    const auto offset = reinterpret_cast<std::uintptr_t>(node) - chunk.base();
    const std::size_t slot = offset / sizeof(Slot);
    node->~LayoutNode();
    chunk.used[slot] = 0;
    chunk.free.push_back(static_cast<std::uint16_t>(slot));
    --chunk.live;
    --live_;
    room_hint_ = std::min(room_hint_, chunk_index);
}

std::size_t LayoutNodePool::chunk_of(const LayoutNode* node) const noexcept {
    const auto address = reinterpret_cast<std::uintptr_t>(node);
    const auto it = std::upper_bound(
        index_.begin(), index_.end(), address,
        [](std::uintptr_t value, const auto& entry) { return value < entry.first; });
    return std::prev(it)->second;
}

void LayoutNodePool::rebuild_index() {
    index_.clear();
    for (std::size_t i = 0; i < chunks_.size(); ++i) {
        index_.emplace_back(chunks_[i]->base(), i);
    }
    std::sort(index_.begin(), index_.end());
}

void LayoutNodePool::pop_chunk() {
    chunks_.pop_back();
    rebuild_index();
    room_hint_ = std::min(room_hint_, chunks_.size());
}

void LayoutNodePool::trim() {
    const std::size_t keep = std::max(kRetainFreeSlots, live_ / 4);
    while (!chunks_.empty() && chunks_.back()->live == 0 && free_slots() - kChunkSlots >= keep) {
        pop_chunk();
    }
}

void LayoutNodePool::drop_empty_tail() {
    while (!chunks_.empty() && chunks_.back()->live == 0) {
        pop_chunk();
    }
}

LayoutNode* LayoutNodePool::next_live(std::size_t chunk, std::size_t& cursor) noexcept {
    Chunk& c = *chunks_[chunk];
    while (cursor < kChunkSlots) {
        const std::size_t slot = cursor++;
        if (c.used[slot] != 0) {
            return c.node_at(slot);
        }
    }
    return nullptr;
}

std::size_t LayoutNodePool::live_in_chunk(std::size_t chunk) const noexcept {
    return chunk < chunks_.size() ? chunks_[chunk]->live : 0;
}

std::size_t LayoutNodePool::free_below(std::size_t chunk) const noexcept {
    std::size_t total = 0;
    const std::size_t limit = std::min(chunk, chunks_.size());
    for (std::size_t i = 0; i < limit; ++i) {
        total += chunks_[i]->free.size();
    }
    return total;
}

std::size_t LayoutNodePool::bytes() const noexcept {
    return chunks_.size() * kChunkSlots * sizeof(Slot);
}

} // namespace tessera::ui::layout::ctx
