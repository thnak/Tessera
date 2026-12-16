// SPDX-License-Identifier: MIT

#include "context/node_layout_cache.hpp"

namespace tessera::ui::layout::ctx {

NodeLayoutCache::Slot* NodeLayoutCache::measure_slot(std::size_t index) noexcept {
    if (index < kInlineMeasureSlots) {
        return &inline_[index];
    }
    return overflow_ ? &(*overflow_)[index - kInlineMeasureSlots] : nullptr;
}

const NodeLayoutCache::Slot* NodeLayoutCache::measure_slot(std::size_t index) const noexcept {
    if (index < kInlineMeasureSlots) {
        return &inline_[index];
    }
    return overflow_ ? &(*overflow_)[index - kInlineMeasureSlots] : nullptr;
}

const ContextOutput* NodeLayoutCache::lookup(const ContextKey& key, RunMode mode) const noexcept {
    if (final_.used && final_.key == key) {
        return &final_.output;
    }
    if (mode == RunMode::PerformLayout) {
        return nullptr;
    }
    for (std::size_t i = 0; i < kMeasureSlots; ++i) {
        const Slot* slot = measure_slot(i);
        if (slot == nullptr) {
            break;
        }
        if (slot->used && slot->key == key) {
            return &slot->output;
        }
    }
    return nullptr;
}

void NodeLayoutCache::store(const ContextKey& key, RunMode mode, const ContextOutput& output) {
    if (mode == RunMode::PerformLayout) {
        final_.key = key;
        final_.output = output;
        final_.used = true;
        return;
    }
    Slot* target = nullptr;
    Slot* free_slot = nullptr;
    for (std::size_t i = 0; i < kMeasureSlots; ++i) {
        Slot* slot = measure_slot(i);
        if (slot == nullptr) {
            break;
        }
        if (slot->used && slot->key == key) {
            target = slot;
            break;
        }
        if (!slot->used && free_slot == nullptr) {
            free_slot = slot;
        }
    }
    if (target == nullptr) {
        target = free_slot;
    }
    if (target == nullptr && overflow_ == nullptr) {
        // The inline slots are full and the third distinct key arrived: the block is allocated now.
        overflow_ = std::make_unique<Overflow>();
        target = &(*overflow_)[0];
    }
    if (target == nullptr) {
        target = measure_slot(cursor_);
        cursor_ = static_cast<std::uint8_t>((cursor_ + 1U) % kMeasureSlots);
    }
    target->key = key;
    target->output = output;
    target->used = true;
}

void NodeLayoutCache::clear() noexcept {
    final_.used = false;
    for (Slot& slot : inline_) {
        slot.used = false;
    }
    if (overflow_) {
        for (Slot& slot : *overflow_) {
            slot.used = false;
        }
    }
    cursor_ = 0;
}

void NodeLayoutCache::shrink() noexcept {
    clear();
    overflow_.reset();
}

std::size_t NodeLayoutCache::measure_count() const noexcept {
    std::size_t count = 0;
    for (std::size_t i = 0; i < kMeasureSlots; ++i) {
        const Slot* slot = measure_slot(i);
        if (slot == nullptr) {
            break;
        }
        if (slot->used) {
            ++count;
        }
    }
    return count;
}

} // namespace tessera::ui::layout::ctx
