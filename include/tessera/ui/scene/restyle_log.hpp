// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"

#include <cstdint>
#include <utility>
#include <vector>

namespace tessera::ui::style {

// What one restyle round touched, so a caller can ask whether it moved any box and which subtrees
// to visit. Split out of `SceneStyleTree`; the tree records into it and `clear` starts a round.
class RestyleLog {
public:
    // A node whose memoised style was dropped, with the layout digest the style had before the drop
    // (0 when it had none). `restyled_layout_changed` compares each against the recomputed style.
    struct Entry {
        const Node* node = nullptr;
        std::uint64_t digest = 0;
    };

    void clear() {
        entries_.clear();
        roots_.clear();
        nodes_.clear();
    }
    void record_entry(const Node& node, std::uint64_t digest) {
        entries_.push_back(Entry{&node, digest});
    }
    // The topmost nodes `restyle_subtree` was called on this round.
    void record_root(const Node& node) {
        roots_.push_back(&node);
    }
    // The nodes `restyle_node` was called on this round: restyled alone, descendants untouched.
    void record_node(const Node& node) {
        nodes_.push_back(&node);
    }
    // Hands the entries over and leaves the log without them: one answer per round.
    [[nodiscard]] std::vector<Entry> take_entries() {
        std::vector<Entry> taken;
        taken.swap(entries_);
        return taken;
    }
    [[nodiscard]] const std::vector<const Node*>& roots() const {
        return roots_;
    }
    [[nodiscard]] const std::vector<const Node*>& nodes() const {
        return nodes_;
    }

private:
    std::vector<Entry> entries_;
    std::vector<const Node*> roots_;
    std::vector<const Node*> nodes_;
};

} // namespace tessera::ui::style
