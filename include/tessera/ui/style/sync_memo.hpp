// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/cascade.hpp"

#include <cstdint>
#include <iterator>
#include <memory>
#include <unordered_map>

namespace tessera::ui::style {

// What a style-to-scene sync last applied for each node: the very style (by identity, see
// `ComputedStyle::identity`) and the box it was resolved against. A node whose restyle kept its
// entries - which the style tree's memo guarantees for a node outside every restyled subtree -
// and whose box did not move needs no second pass, so a sync costs one lookup per unchanged node
// instead of re-deriving what it already applied (issue #711). Bracket one walk with `begin` and
// `sweep`; an entry the walk did not touch (a removed or hidden node) is dropped.
class SyncMemo {
public:
    void begin() {
        ++generation_;
        touched_ = 0;
    }

    // True when `id` was last applied with exactly this style and box; marks it seen.
    [[nodiscard]] bool hit(NodeId id, const ComputedStyle& style, float width = 0.0f,
                           float height = 0.0f) {
        const auto found = entries_.find(id);
        if (found == entries_.end() || !style.has_identity(found->second.style) ||
            found->second.width != width || found->second.height != height) {
            return false;
        }
        touch(found->second);
        return true;
    }

    void put(NodeId id, const ComputedStyle& style, float width = 0.0f, float height = 0.0f) {
        const auto [entry, fresh] = entries_.try_emplace(id);
        if (fresh || entry->second.generation != generation_) {
            ++touched_;
        }
        entry->second = Entry{style.identity(), width, height, generation_};
    }

    void sweep() {
        // Every entry carries this walk's generation: nothing is stale, so the scan (a pointer
        // chase over every node of the scene) has nothing to erase.
        if (touched_ == entries_.size()) {
            return;
        }
        for (auto it = entries_.begin(); it != entries_.end();) {
            it = it->second.generation == generation_ ? std::next(it) : entries_.erase(it);
        }
    }

    void clear() {
        entries_.clear();
        touched_ = 0;
    }

private:
    struct Entry {
        std::shared_ptr<const void> style;
        float width = 0.0f;
        float height = 0.0f;
        std::uint64_t generation = 0;
    };
    void touch(Entry& entry) {
        if (entry.generation != generation_) {
            entry.generation = generation_;
            ++touched_;
        }
    }

    std::unordered_map<NodeId, Entry> entries_;
    std::uint64_t generation_ = 0;
    // Entries stamped with `generation_` since `begin`.
    std::size_t touched_ = 0;
};

} // namespace tessera::ui::style
