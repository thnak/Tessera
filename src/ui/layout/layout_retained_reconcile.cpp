// SPDX-License-Identifier: MIT
//
// Keeping the retained Yoga tree's child lists in step with each pass's input (issue #735, slice D;
// split from layout_retained.cpp): destroying a subtree, and reconciling one container's children.
// A container whose list changed in many places is rebuilt in one step, because one Yoga insert or
// remove is O(children).

#include "layout_retained.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <yoga/Yoga.h>

namespace tessera::ui::layout::detail {
namespace {

// Drops `retained`'s subtree from the id map. The Yoga nodes are already gone, so this only
// releases the `RetainedNode`s; the children are erased before the parent because the parent owns
// the vector the walk is reading.
void forget_subtree(RetainedTreeState& state, RetainedNode* retained) {
    for (RetainedNode* child : retained->children) {
        forget_subtree(state, child);
    }
    state.nodes.erase(retained->id);
    state.pool.release(retained);
}

// True when this pass already reached `retained` or something below it: another parent took the
// node, so the old parent's child list is stale and destroying its subtree would free a node the
// pass still holds (two moves in one frame can even invert an ancestry the retained tree
// remembers).
bool adopted_this_pass(const RetainedTreeState& state, const RetainedNode* retained) {
    if (retained->aux->walk.visited == state.pass) {
        return true;
    }
    for (const RetainedNode* child : retained->children) {
        if (adopted_this_pass(state, child)) {
            return true;
        }
    }
    return false;
}

// A container whose list changed in this many places is rebuilt in one step: one Yoga insert or
// remove is O(children) (a vector shift plus a search), so n of them are quadratic, and a filter
// over a list of thousands hides or shows thousands of rows in a single pass. Below the threshold
// the per-child edits are cheaper than touching every child once.
constexpr std::size_t kBulkReconcileChanges = 8;

// Replaces the child list of `retained` with `desired` in O(children): `dropped` leave, nodes of
// `desired` that are not current children join, the rest stay. Everything that can discard the pass
// is checked before anything is changed.
void reconcile_in_bulk(RetainedTreeState& state, RetainedNode& retained,
                       const std::vector<RetainedNode*>& dropped) {
    ++state.bulk_reconciles;
    const std::uint64_t epoch = ++state.bulk_epoch;
    for (RetainedNode* child : retained.children) {
        child->aux->walk.bulk_mark = epoch;
    }
    for (RetainedNode* child : dropped) {
        child->aux->walk.bulk_mark = 0; // leaving: not a surviving child
    }
    state.yoga_added.clear();
    for (RetainedNode* want : retained.aux->lists.desired) {
        if (want->aux->walk.bulk_mark == epoch) {
            continue;
        }
        if (YGNodeGetOwner(want->node) != nullptr) {
            // The node moved to a different parent: discard the pass, as the per-child path does.
            state.restart = true;
            return;
        }
        state.yoga_added.push_back(want->node);
    }
    // Whether the surviving children kept their relative order: walk both lists skipping the
    // nodes that only one of them has.
    bool reordered = false;
    {
        std::size_t at = 0;
        for (RetainedNode* want : retained.aux->lists.desired) {
            if (want->aux->walk.bulk_mark != epoch) {
                continue;
            }
            while (at < retained.children.size() &&
                   retained.children[at]->aux->walk.bulk_mark != epoch) {
                ++at;
            }
            if (at >= retained.children.size() || retained.children[at] != want) {
                reordered = true;
                break;
            }
            ++at;
        }
    }
    state.yoga_dropped.clear();
    for (RetainedNode* child : dropped) {
        state.yoga_dropped.push_back(child->node);
    }
    state.yoga_children.clear();
    for (RetainedNode* want : retained.aux->lists.desired) {
        state.yoga_children.push_back(want->node);
    }
    YGNodeSpliceChildren(retained.node, state.yoga_dropped.data(), state.yoga_dropped.size(),
                         state.yoga_added.data(), state.yoga_added.size(),
                         state.yoga_children.data(), state.yoga_children.size());
    retained.children.assign(retained.aux->lists.desired.begin(),
                             retained.aux->lists.desired.end());
    for (RetainedNode* want : retained.aux->lists.desired) {
        want->parent = &retained;
    }
    for (RetainedNode* child : dropped) {
        destroy_subtree(state, child);
    }
    if (reordered) {
        ++state.structure_epoch;
    }
}

} // namespace

void destroy_subtree(RetainedTreeState& state, RetainedNode* retained) {
    YGNodeFreeRecursive(retained->node);
    forget_subtree(state, retained);
}

// Makes the Yoga child list match `retained.desired`, which is in layout order. Single edits use
// YGNodeInsertChild/YGNodeRemoveChild and the bulk path YGNodeSpliceChildren, because both
// maintain Yoga's `contentsChildrenCount_` - the counter that decides whether `display: contents`
// children have to be skipped - and a stale-low count would make Yoga lay out a `display: contents`
// node as a real box.
void reconcile_children(RetainedTreeState& state, RetainedNode& retained) {
    YGNodeRef node = retained.node;
    // A steady frame keeps every child in place. Checking that first is one pass; everything below
    // is only for a container whose list moved.
    if (retained.children == retained.aux->lists.desired) {
        return;
    }
    // Which current children are not wanted any more. `desired_slot` answers "is this child in
    // `desired`" without a scan: the removal pass used to search `desired` for every existing
    // child, which is quadratic in a container with thousands of children (a filter over a
    // 30 000-row list spent about 13 percent of the UI thread there).
    for (std::size_t i = 0; i < retained.aux->lists.desired.size(); ++i) {
        retained.aux->lists.desired[i]->aux->walk.desired_slot = static_cast<std::uint32_t>(i);
    }
    std::vector<RetainedNode*>& dropped = state.dropped_scratch;
    dropped.clear();
    for (RetainedNode* child : retained.children) {
        const std::uint32_t slot = child->aux->walk.desired_slot;
        if (slot >= retained.aux->lists.desired.size() ||
            retained.aux->lists.desired[slot] != child) {
            dropped.push_back(child);
        }
    }
    for (RetainedNode* child : dropped) {
        if (adopted_this_pass(state, child)) {
            // Moved out from under this parent: discard the pass and run one from scratch (the same
            // answer `reconcile_children` gives a node that arrives from another parent below).
            state.restart = true;
            return;
        }
    }
    const std::size_t kept = retained.children.size() - dropped.size();
    const std::size_t added = retained.aux->lists.desired.size() - kept;
    std::size_t edits = 0;
    bool bulk = dropped.size() + added >= kBulkReconcileChanges;
    // Inserting and removing children is spliced into the box list; reordering the ones that stay
    // is not, and bumps the epoch below.
    bool reordered = false;
    if (!bulk) {
        for (RetainedNode* child : dropped) {
            YGNodeRemoveChild(node, child->node);
            retained.children.erase(
                std::find(retained.children.begin(), retained.children.end(), child));
            destroy_subtree(state, child);
        }
        for (std::size_t i = 0; i < retained.aux->lists.desired.size(); ++i) {
            RetainedNode* want = retained.aux->lists.desired[i];
            if (i < retained.children.size() && retained.children[i] == want) {
                continue;
            }
            if (++edits >= kBulkReconcileChanges) {
                // Many moves (a sort, a reversal): the rest is done in one step. The lists agree
                // here, so the rebuild below needs nothing dropped.
                bulk = true;
                dropped.clear();
                break;
            }
            const auto found = std::find(retained.children.begin() + static_cast<std::ptrdiff_t>(i),
                                         retained.children.end(), want);
            if (found != retained.children.end()) {
                reordered = true;
                YGNodeRemoveChild(node, want->node);
                retained.children.erase(found);
            } else if (YGNodeGetOwner(want->node) != nullptr) {
                // The node moved to a different parent. Reconciling that in place would need a
                // second pass over the whole tree, so the pass is discarded and one from-scratch
                // pass runs.
                state.restart = true;
                return;
            }
            YGNodeInsertChild(node, want->node, i);
            retained.children.insert(retained.children.begin() + static_cast<std::ptrdiff_t>(i),
                                     want);
            want->parent = &retained;
        }
    } else {
        // Nothing has been changed yet: `dropped` is the whole set that leaves.
    }
    if (bulk) {
        reconcile_in_bulk(state, retained, dropped);
        if (state.restart) {
            return;
        }
    }
    if (reordered) {
        ++state.structure_epoch;
    }
    retained.aux->walk.shape_changed = true;
    for (RetainedNode* up = &retained; up != nullptr; up = up->parent) {
        up->aux->walk.shape_below = true;
    }
}

} // namespace tessera::ui::layout::detail
