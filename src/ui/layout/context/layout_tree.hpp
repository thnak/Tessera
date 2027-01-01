// SPDX-License-Identifier: MIT
//
// The retained layout store (ADR-143 section 3.6): one `LayoutNode` per scene node id in pooled,
// pointer-stable storage, the tree links, the table of contexts, the counters and the invalidation
// that ties the per-node cache to the dirty flags. Layout runs on the UI thread; nothing here is
// static or shared.

#pragma once

#include "calc_length.hpp"
#include "context/context_counters.hpp"
#include "context/layout_node.hpp"
#include "context/layout_node_pool.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>
#include <unordered_map>
#include <vector>

namespace tessera::ui::text {
class TextMeasureCache;
}

namespace tessera::ui::layout::ctx {

class LayoutTree;

// A context is a function of (tree, node, input); it holds no state. The dispatcher calls it
// through this table by `ContextKind`, so a node costs a one-byte switch and no virtual call. The
// abstract `LayoutContext` class of the ADR sketch is the contract these functions implement.
using ContextFn = ContextOutput (*)(LayoutTree& tree, LayoutNode& node, const ContextInput& input);

// A context declares whether a child-dirty node may keep its last layout and only re-lay out its
// dirty descendants (the size-stable keep, ADR-143 sections 3.4 and 6.1). Null means never keep.
using KeepFn = bool (*)(const LayoutNode& node) noexcept;

// The children of a node that take part in its context's layout: absolute and fixed children are
// skipped (the dispatcher places them after the context returns, section 3.5).
class InFlowChildren {
public:
    class Iterator {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = LayoutNode;
        using difference_type = std::ptrdiff_t;
        using pointer = LayoutNode*;
        using reference = LayoutNode&;

        Iterator() = default;
        Iterator(LayoutNode* const* current, LayoutNode* const* end) noexcept
            : current_(current),
              end_(end) {
            skip();
        }
        [[nodiscard]] LayoutNode& operator*() const noexcept {
            return **current_;
        }
        [[nodiscard]] LayoutNode* operator->() const noexcept {
            return *current_;
        }
        Iterator& operator++() noexcept {
            ++current_;
            skip();
            return *this;
        }
        Iterator operator++(int) noexcept {
            Iterator copy = *this;
            ++*this;
            return copy;
        }
        [[nodiscard]] bool operator==(const Iterator& other) const noexcept {
            return current_ == other.current_;
        }

    private:
        void skip() noexcept {
            while (current_ != end_ && (*current_)->is_out_of_flow()) {
                ++current_;
            }
        }
        LayoutNode* const* current_ = nullptr;
        LayoutNode* const* end_ = nullptr;
    };

    explicit InFlowChildren(const std::vector<LayoutNode*>& children) noexcept
        : begin_(children.data()),
          end_(children.data() + children.size()) {}
    [[nodiscard]] Iterator begin() const noexcept {
        return Iterator(begin_, end_);
    }
    [[nodiscard]] Iterator end() const noexcept {
        return Iterator(end_, end_);
    }

private:
    LayoutNode* const* begin_;
    LayoutNode* const* end_;
};

class LayoutTree {
public:
    // Old address to new address of every node one compaction moved.
    using Moves = std::unordered_map<LayoutNode*, LayoutNode*>;

    LayoutTree() = default;
    LayoutTree(const LayoutTree&) = delete;
    LayoutTree& operator=(const LayoutTree&) = delete;

    // A new, parentless, dirty node, or null when `id` is taken.
    [[nodiscard]] LayoutNode* create(std::uint64_t id);
    [[nodiscard]] LayoutNode* find(std::uint64_t id) const noexcept;
    // The root is the node the engine lays out; its padding box is the containing block of the
    // absolute nodes no positioned ancestor claims.
    void set_root(LayoutNode* root) noexcept {
        root_ = root;
    }
    [[nodiscard]] LayoutNode* root() const noexcept {
        return root_;
    }

    // Replaces `remove_count` children of `parent` from `at` with `insert` in one step: no child
    // is visited, the removed subtrees are destroyed and `parent` is invalidated. Inserted nodes
    // must be parentless (a node never changes parent in place).
    void splice_children(LayoutNode& parent, std::size_t at, std::size_t remove_count,
                         std::span<LayoutNode* const> insert);
    // Removes `node` from its parent's child list without destroying it, so the sync can adopt it
    // under a new parent (a `display: contents` host disappearing, a row leaving a wrapper). The
    // caller must attach it again in the same pass.
    void detach(LayoutNode& node) noexcept;
    // Detaches `node` from its parent (if any) and destroys it with its subtree.
    void destroy_subtree(LayoutNode& node);
    // Makes `parent`'s child list equal `desired` while keeping the surviving nodes' identity.
    // Nodes leaving are destroyed; newly inserted nodes must be parentless (a move is the caller's
    // fallback). Returns true when the list changed.
    bool reconcile_children(LayoutNode& parent, std::span<LayoutNode* const> desired);

    // Applies a node's resolved style. Nothing happens when `digest` equals the stored one; else
    // the node is invalidated.
    void set_style(LayoutNode& node, ContextKind kind, const ResolvedStyle& style,
                   std::uint64_t digest);
    // Applies a resolved style unconditionally (the retained sync compares the values itself, so a
    // viewport change that alters a resolved length invalidates even when the input digest did
    // not move). Records a style change for the size-stable keep.
    void assign_style(LayoutNode& node, ContextKind kind, const ResolvedStyle& style,
                      std::uint64_t digest);
    // What keeps the `Calc` lengths of `node`'s style valid (calc_length.hpp). Held here, not in
    // the style: almost no node has one, and the node budget is fixed. Set after the style it
    // belongs to, so the one it replaces outlives the comparison of the two.
    void set_calc_hold(const LayoutNode& node, const CalcHold& hold) {
        if (hold.refs != nullptr) {
            calc_holds_.insert_or_assign(&node, hold);
        } else if (!calc_holds_.empty()) {
            calc_holds_.erase(&node);
        }
    }
    // Clears `node`'s cache, marks it dirty and marks its ancestors child-dirty up to the first
    // one already marked. The ancestors' caches are not cleared (the size-stable rule of slice 3
    // may keep them); a child-dirty node is not answered from its cache until it is laid out again.
    void invalidate(LayoutNode& node) noexcept;
    // Viewport and font-size changes: every node's results are stale.
    void invalidate_all() noexcept;
    // Marks `node` and its ancestors as needing their emitted box checked by the incremental box
    // walk (ADR-143 section 13). The dispatcher calls it for every `PerformLayout` it computes, so
    // a node re-laid out through a cache miss (never invalidated) still reaches the walk; the
    // climb stops at the first node already marked, because a marked node above it was marked on
    // the path from another box-dirty node and the walk clears the bit only after the pass.
    void mark_box_dirty(LayoutNode& node) noexcept;
    void set_viewport(Size viewport);
    [[nodiscard]] Size viewport() const noexcept {
        return viewport_;
    }

    [[nodiscard]] static InFlowChildren in_flow_children(const LayoutNode& node) noexcept {
        return InFlowChildren(node.children);
    }

    void set_context(ContextKind kind, ContextFn fn) noexcept {
        contexts_[kind_index(kind)] = fn;
    }
    [[nodiscard]] ContextFn context(ContextKind kind) const noexcept {
        return contexts_[kind_index(kind)];
    }
    void set_keep_fn(ContextKind kind, KeepFn fn) noexcept {
        keep_[kind_index(kind)] = fn;
    }
    [[nodiscard]] KeepFn keep_fn(ContextKind kind) const noexcept {
        return keep_[kind_index(kind)];
    }
    [[nodiscard]] ContextCounters& counters() noexcept {
        return counters_;
    }
    [[nodiscard]] const ContextCounters& counters() const noexcept {
        return counters_;
    }

    // The text measure cache the leaf context measures through (owned by the engine, not the
    // tree; null when a tree holds no text).
    void set_text_cache(text::TextMeasureCache* cache) noexcept {
        text_cache_ = cache;
    }
    [[nodiscard]] text::TextMeasureCache* text_cache() const noexcept {
        return text_cache_;
    }

    // Moves the nodes of the highest chunks into holes of lower ones and returns the emptied
    // chunks; returns the number of nodes moved. Cheap when nothing is sparse.
    std::size_t compact();
    // List entries the last `compact` walked to repoint moved nodes. Tests hold it to the size of
    // the lists, so the cost cannot grow with moves times siblings again.
    [[nodiscard]] std::size_t compact_links_visited() const noexcept {
        return compact_links_visited_;
    }
    // Frees surplus empty chunks (once per pass, like the retained pool's trim).
    void trim() {
        pool_.trim();
    }

    [[nodiscard]] std::size_t node_count() const noexcept {
        return pool_.live();
    }
    [[nodiscard]] const LayoutNodePool& pool() const noexcept {
        return pool_;
    }

private:
    [[nodiscard]] static std::uint32_t contribution(const LayoutNode& node) noexcept;
    static void adjust_above(const LayoutNode& node, std::int64_t delta) noexcept;
    void invalidate_impl(LayoutNode& node, bool style_change) noexcept;
    void destroy_recursive(LayoutNode& node) noexcept;
    void relocate(LayoutNode* from, LayoutNode* to, Moves& moves);
    void repoint_lists(const Moves& moves);

    LayoutNodePool pool_;
    std::unordered_map<std::uint64_t, LayoutNode*> nodes_;
    // By node address: a released slot's entry goes with it, and `compact` moves it.
    std::unordered_map<const LayoutNode*, CalcHold> calc_holds_;
    std::array<ContextFn, kContextKindCount> contexts_{};
    std::array<KeepFn, kContextKindCount> keep_{};
    ContextCounters counters_;
    text::TextMeasureCache* text_cache_ = nullptr;
    LayoutNode* root_ = nullptr;
    std::size_t compact_links_visited_ = 0;
    Size viewport_;
};

} // namespace tessera::ui::layout::ctx
