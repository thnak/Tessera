// SPDX-License-Identifier: MIT
//
// Which subtrees of the retained layout input a pass may keep (issue #735 follow-up, object-size
// rules in docs/guides/code-style.md, "Where the layout-input phase goes").
//
// Building the input rewrites one `LayoutInput` per node every pass, and at 12k nodes the walk
// through each node's `PaintData` is most of it. A subtree whose nodes carry no style, layout or
// paint dirt, and that no restyle reached, is exactly what the last pass wrote, so the pass skips
// it and takes its signature from `LayoutInput::subtree_signature`.
//
// "Exactly what the last pass wrote" needs more than the dirty flags, because a flag is consumed by
// `end_frame`:
//   * a frame that left the input unbuilt while dirt existed (the layout-unchanged gate) leaves
//     `stale` set, and the next pass rebuilds everything;
//   * a restyle the flags cannot attribute to one node (`!incremental`, a sheet that reads
//     siblings or `:has()`), a changed scene shape, or changed safe-area insets forces a full
//     rebuild;
//   * a restyle root rebuilds its whole subtree (descendants inherit), and the ancestors on the way
//     to it are visited, nothing more.
//
// Two kinds of dirt do not by themselves force a rebuild, because nothing they stand for reaches
// the input (host_layout_gate.cpp): the Layout and Paint a keyed list puts on a row it detached and
// inserted again, and the Paint that `apply_layout` puts on a leaf it moved. Both are kept when the
// node has no style dirt, carries no text payload and every child is kept.

#pragma once

#include "tessera/ui/dirty.hpp"
#include "tessera/ui/dormancy.hpp"
#include "tessera/ui/frame/layout_motion.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::ui {
class Node;
}
namespace tessera::ui::layout {
struct LayoutInput;
}

namespace tessera::app {

// The dirt that can change a layout input: its style, its layout flags, or the text and wrap its
// paint payload carries.
inline constexpr ui::Dirty kInputDirt = ui::Dirty::Style | ui::Dirty::Layout | ui::Dirty::Paint;

// A set of node addresses that are only compared: open addressing over one array that keeps its
// capacity across `clear`, so the per-pass roots and path sets cost no allocation after the first
// busy frame (a node-based `std::unordered_set` freed and allocated one node per member per pass).
class NodePtrSet {
public:
    // True when `node` was not a member yet.
    bool insert(const ui::Node* node) {
        if ((size_ + 1) * 2 > cells_.size()) {
            grow();
        }
        const std::size_t mask = cells_.size() - 1;
        std::size_t at = home(node, mask);
        while (cells_[at] != nullptr) {
            if (cells_[at] == node) {
                return false;
            }
            at = (at + 1) & mask;
        }
        cells_[at] = node;
        ++size_;
        return true;
    }
    template<class It> void insert(It first, It last) {
        for (; first != last; ++first) {
            insert(*first);
        }
    }
    [[nodiscard]] bool contains(const ui::Node* node) const {
        if (size_ == 0) {
            return false;
        }
        const std::size_t mask = cells_.size() - 1;
        for (std::size_t at = home(node, mask); cells_[at] != nullptr; at = (at + 1) & mask) {
            if (cells_[at] == node) {
                return true;
            }
        }
        return false;
    }
    [[nodiscard]] bool empty() const noexcept {
        return size_ == 0;
    }
    void clear() {
        if (size_ != 0) {
            std::fill(cells_.begin(), cells_.end(), nullptr);
            size_ = 0;
        }
    }

private:
    [[nodiscard]] static std::size_t home(const ui::Node* node, std::size_t mask) {
        const std::uint64_t mixed =
            (reinterpret_cast<std::uintptr_t>(node) >> 4) * 0x9E3779B97F4A7C15ULL;
        return static_cast<std::size_t>(mixed >> 32) & mask;
    }
    void grow() {
        std::vector<const ui::Node*> old(cells_.empty() ? 16 : cells_.size() * 2, nullptr);
        old.swap(cells_);
        const std::size_t mask = cells_.size() - 1;
        for (const ui::Node* member : old) {
            if (member != nullptr) {
                std::size_t at = home(member, mask);
                while (cells_[at] != nullptr) {
                    at = (at + 1) & mask;
                }
                cells_[at] = member;
            }
        }
    }

    std::vector<const ui::Node*> cells_;
    std::size_t size_ = 0;
};

struct LayoutInputReuse {
    // Shapes the style of a parked node (ADR-087); null when nothing is parked.
    ui::frame::Dormancy* dormancy = nullptr;
    // Pins a resizing node to its tweened size and applies CSS layout overlays; null when idle.
    ui::frame::LayoutMotion* motion = nullptr;
    // More restyle roots than this and a full rebuild is cheaper than tracking them. A window
    // change (rows parked or woken) restyles a hundred small subtrees, still far from the tree.
    static constexpr std::size_t kMaxRoots = 512;

    // The retained input may disagree with the scene in a way the dirty flags no longer show.
    bool stale = true;
    // A pass built the input since the last `end_frame`.
    bool built_this_frame = false;
    // The scene shape the input was built for (`scene_structure_epoch`).
    std::uint64_t structure_epoch = 0;

    // Input dirt that a frame cleared without the layout pass seeing it (a frame that only
    // repainted): the nodes to rebuild whole (`pending_roots`) or alone (the rest of
    // `pending_path`, which is closed upward like `path`) at the next pass, instead of rebuilding
    // the whole input. Pointers are only compared, never dereferenced, so a node destroyed since
    // is harmless: a pointer reused by a new node costs one extra rebuild.
    // Vectors that keep their capacity, so a frame that only repaints allocates nothing here.
    static constexpr std::size_t kMaxPending = 512;
    std::vector<const ui::Node*> pending_roots;
    std::vector<const ui::Node*> pending_path;

    // Per pass. `force_all` rebuilds every node. Otherwise `roots` are the restyled subtrees to
    // rebuild whole and `path` holds their ancestors, which are visited so the pass reaches them.
    // `path` is closed upward (a member's parent is a member), so a pass only asks about the
    // children of a node that is itself on the path.
    bool force_all = true;
    NodePtrSet roots;
    NodePtrSet path;
};

// Records, below `node`, the nodes that carry input dirt of their own into `reuse.pending_*`, for a
// frame that cleared the flags without a layout pass. False when there are too many to be worth
// tracking, which makes the caller rebuild the whole input instead.
bool remember_input_dirt(const ui::Node& node, LayoutInputReuse& reuse);

// A retained input that a pass may keep as it is (layout_input_keep.cpp): built for `node`, nothing
// under the node dirty, no restyle root on or above it. `on_path` says the caller has not already
// ruled the path out.
[[nodiscard]] bool keep_input(const ui::Node& node, const ui::layout::LayoutInput& input,
                              const LayoutInputReuse& reuse, bool on_path);

// A node that was only moved (a keyed list detached it and inserted it again): its own input is
// unchanged and every child's retained input can be kept (layout_input_keep.cpp).
[[nodiscard]] bool moved_node_keepable(const ui::Node& node, const ui::layout::LayoutInput& input,
                                       const LayoutInputReuse& reuse, bool on_path);

} // namespace tessera::app
