// SPDX-License-Identifier: MIT
//
// The children detached from a parent since the last style pass, and the parent each one left (see
// style_mark_log.hpp). A keyed list reorder detaches every row and inserts each one back, and a row
// that comes back under the same parent has the same ancestors and the same selector view, so it
// owes no restyle; one that comes back later, or elsewhere, may have lost an ancestor's change
// while it was away. The bound keeps an app that never runs a style pass from growing the table.

#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace tessera::ui {

class Node;

// Open addressing with a generation stamp, so forgetting everything is one increment, and a steady
// churn allocates nothing once the table has reached its working size (a table full of deleted
// entries is rehashed in place, not grown). A slot whose child is null is a deleted entry: it keeps
// its probe chain.
class DetachedTable {
public:
    static constexpr std::size_t kMaxLive = 1u << 15;

    void note(const Node* child, const Node* parent) {
        if (live_ >= kMaxLive) {
            return;
        }
        if ((used_ + 1) * 2 > slots_.size()) {
            rebuild(live_ * 4 < slots_.size() ? slots_.size() : slots_.size() * 2);
        }
        Slot& slot = slots_[find_slot(child)];
        if (slot.generation != generation_) {
            ++used_;
            ++live_;
        }
        slot = Slot{child, parent, generation_};
    }
    // The parent `child` left in this pass, and forgets it; null when it did not leave one.
    const Node* take(const Node* child) {
        if (live_ == 0) {
            return nullptr;
        }
        Slot& slot = slots_[find_slot(child)];
        if (slot.generation != generation_) {
            return nullptr;
        }
        const Node* parent = slot.parent;
        slot.child = nullptr;
        --live_;
        return parent;
    }
    void erase(const Node* child) {
        if (live_ != 0) {
            (void)take(child);
        }
    }
    void clear() {
        ++generation_;
        used_ = 0;
        live_ = 0;
    }
    [[nodiscard]] bool empty() const {
        return live_ == 0;
    }

private:
    struct Slot {
        const Node* child = nullptr;
        const Node* parent = nullptr;
        std::uint64_t generation = 0;
    };
    static std::size_t hash(const Node* child) {
        return static_cast<std::size_t>(
            ((reinterpret_cast<std::uintptr_t>(child) >> 4) * 0x9E3779B97F4A7C15ull) >> 20);
    }
    // The slot holding `child` (live or deleted-by-take: a taken slot keeps a null child and so
    // never matches), or the first slot of an older generation where it would go.
    [[nodiscard]] std::size_t find_slot(const Node* child) const {
        const std::size_t mask = slots_.size() - 1;
        std::size_t at = hash(child) & mask;
        while (slots_[at].generation == generation_ && slots_[at].child != child) {
            at = (at + 1) & mask;
        }
        return at;
    }
    void rebuild(std::size_t size) {
        if (size < 1024) {
            size = 1024;
        }
        scratch_.clear();
        scratch_.reserve(size / 2 + 1); // live entries never exceed half the table
        for (const Slot& slot : slots_) {
            if (slot.generation == generation_ && slot.child != nullptr) {
                scratch_.push_back(slot);
            }
        }
        slots_.assign(size, Slot{});
        used_ = 0;
        live_ = 0;
        for (const Slot& slot : scratch_) {
            note(slot.child, slot.parent);
        }
    }

    std::vector<Slot> slots_;
    std::vector<Slot> scratch_;
    std::uint64_t generation_ = 1;
    std::size_t used_ = 0;
    std::size_t live_ = 0;
};

} // namespace tessera::ui
