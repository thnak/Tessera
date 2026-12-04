// SPDX-License-Identifier: MIT
//
// The retained Yoga tree (issue #735, slice D): one `YGNode` per node id, kept across frames. A
// node's style is rebuilt only when its layout digest changed, and Yoga propagates the dirtiness
// from there, so a size change re-applies one node's style instead of every node's.
//
// The tree owns everything a measure callback reads - the text, its resolved `text::TextStyle`, the
// padding the text-fit fact uses, and a grid container's whole subtree input - and the callback
// context is the `RetainedNode` itself. A callback therefore cannot outlive its storage: the
// `RetainedNode` lives in `RetainedTreeState::nodes` exactly as long as the `YGNode` that points at
// it, and both are destroyed together.

#include "layout_cold.hpp"
#include "layout_measure.hpp"
#include "layout_retained.hpp"
#include "layout_style.hpp"
#include "tessera/ui/layout/layout_signature.hpp"
#include "tessera/ui/style/layout_digest.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>

#include <yoga/Yoga.h>

namespace tessera::ui::layout::detail {
namespace {

using detail::apply_block_auto_margin_fill;
using detail::apply_parent_fill_style;
using detail::apply_root_min_height;
using detail::apply_style;
using detail::is_keyword;
using detail::order_value;
using detail::paint_padding_px;
using detail::parent_fill_of;
using detail::ParentFill;
using detail::root_auto_margin_offset;
using detail::with_element_font_size;

// The measure callbacks. Their context is the `RetainedNode` itself, so what a callback reads lives
// exactly as long as the Yoga node that points at it: no per-frame context object, and nothing that
// can dangle when the `LayoutInput` tree dies with the call.
YGSize measure_text(YGNodeConstRef node, float width, YGMeasureMode width_mode, float height,
                    YGMeasureMode height_mode) {
    auto* retained = static_cast<RetainedNode*>(YGNodeGetContext(node));
    if (retained == nullptr || retained->owner == nullptr || retained->owner->cache == nullptr) {
        return YGSize{0.0f, 0.0f};
    }
    return measure_text_box(retained->text, retained->text_style, *retained->owner->cache, width,
                            width_mode, height, height_mode);
}

YGSize measure_grid(YGNodeConstRef node, float width, YGMeasureMode width_mode, float height,
                    YGMeasureMode height_mode) {
    auto* retained = static_cast<RetainedNode*>(YGNodeGetContext(node));
    if (retained == nullptr || retained->owner == nullptr || retained->grid_input == nullptr) {
        return YGSize{0.0f, 0.0f};
    }
    return measure_grid_box(*retained->grid_input, retained->owner->viewport,
                            *retained->owner->cache, width, width_mode, height, height_mode);
}

// Drops `retained`'s subtree from the id map. The Yoga nodes are already gone, so this only
// releases the `RetainedNode`s; the children are erased before the parent because the parent owns
// the vector the walk is reading.
void forget_subtree(RetainedTreeState& state, RetainedNode* retained) {
    for (RetainedNode* child : retained->children) {
        forget_subtree(state, child);
    }
    state.nodes.erase(retained->id);
}

// True when this pass already reached `retained` or something below it: another parent took the
// node, so the old parent's child list is stale and destroying its subtree would free a node the
// pass still holds (two moves in one frame can even invert an ancestry the retained tree
// remembers).
bool adopted_this_pass(const RetainedTreeState& state, const RetainedNode* retained) {
    if (retained->visited == state.pass) {
        return true;
    }
    for (const RetainedNode* child : retained->children) {
        if (adopted_this_pass(state, child)) {
            return true;
        }
    }
    return false;
}

void destroy_subtree(RetainedTreeState& state, RetainedNode* retained) {
    YGNodeFreeRecursive(retained->node);
    forget_subtree(state, retained);
}

// Discards the whole tree. Every node is either attached to an owner or is the root of a detached
// fragment (a pass that restarted mid-sync can leave one), so the ownerless nodes are collected
// first and each fragment is then freed exactly once. Collecting before freeing matters: freeing a
// fragment root deletes its descendants' Yoga nodes, so reading an owner afterwards would be a
// use-after-free.
void reset(RetainedTreeState& state) {
    std::vector<YGNodeRef> fragments;
    for (auto& entry : state.nodes) {
        if (YGNodeGetOwner(entry.second->node) == nullptr) {
            fragments.push_back(entry.second->node);
        }
    }
    for (YGNodeRef fragment : fragments) {
        YGNodeFreeRecursive(fragment);
    }
    state.nodes.clear();
    state.root = nullptr;
    state.primed = false;
    ++state.structure_epoch;
}

// Makes the Yoga child list match `retained.desired`, which is in layout order. Insert and remove
// rather than `YGNodeSetChildren`, because only those maintain Yoga's `contentsChildrenCount_` -
// the counter that decides whether `display: contents` children have to be skipped - and a
// stale-low count would make Yoga lay out a `display: contents` node as a real box.
void reconcile_children(RetainedTreeState& state, RetainedNode& retained) {
    YGNodeRef node = retained.node;
    // A steady frame keeps every child in place. Checking that first is one pass; the removal scan
    // below searches `desired` for every existing child, which is quadratic in a container with
    // thousands of children (a 2.3k-row list spent ~4 percent of the incremental frame there).
    if (retained.children == retained.desired) {
        return;
    }
    // Inserting and removing children is spliced into the box list; reordering the ones that stay
    // is not, and bumps the epoch below.
    bool reordered = false;
    for (std::size_t i = retained.children.size(); i-- > 0;) {
        RetainedNode* child = retained.children[i];
        if (std::find(retained.desired.begin(), retained.desired.end(), child) !=
            retained.desired.end()) {
            continue;
        }
        if (adopted_this_pass(state, child)) {
            // Moved out from under this parent: discard the pass and run one from scratch (the same
            // answer `reconcile_children` gives a node that arrives from another parent below).
            state.restart = true;
            return;
        }
        YGNodeRemoveChild(node, child->node);
        retained.children.erase(retained.children.begin() + static_cast<std::ptrdiff_t>(i));
        destroy_subtree(state, child);
    }
    for (std::size_t i = 0; i < retained.desired.size(); ++i) {
        RetainedNode* want = retained.desired[i];
        if (i < retained.children.size() && retained.children[i] == want) {
            continue;
        }
        const auto found = std::find(retained.children.begin() + static_cast<std::ptrdiff_t>(i),
                                     retained.children.end(), want);
        if (found != retained.children.end()) {
            reordered = true;
            YGNodeRemoveChild(node, want->node);
            retained.children.erase(found);
        } else if (YGNodeGetOwner(want->node) != nullptr) {
            // The node moved to a different parent. Reconciling that in place would need a second
            // pass over the whole tree, so the pass is discarded and one from-scratch pass runs.
            state.restart = true;
            return;
        }
        YGNodeInsertChild(node, want->node, i);
        retained.children.insert(retained.children.begin() + static_cast<std::ptrdiff_t>(i), want);
        want->parent = &retained;
    }
    if (reordered) {
        ++state.structure_epoch;
    }
    retained.shape_changed = true;
    for (RetainedNode* up = &retained; up != nullptr; up = up->parent) {
        up->shape_below = true;
    }
}

// Switches how `retained` is measured. Yoga forbids a measure function on a node with children and
// children on a node with a measure function, so a container that becomes a leaf drops its subtree
// first and a leaf that becomes a container clears its measure function first.
void set_measure(RetainedTreeState& state, RetainedNode& retained, RetainedMeasure next) {
    // A node no box walk has reached yet is not in the box list, so a new node taking its measure
    // function changes nothing the list holds; one that is in it changes what its range contains.
    if (retained.first_box != RetainedNode::kNoBox) {
        ++state.structure_epoch;
    }
    if (next == RetainedMeasure::None) {
        YGNodeSetMeasureFunc(retained.node, nullptr);
        YGNodeSetContext(retained.node, nullptr);
    } else {
        for (RetainedNode* child : retained.children) {
            destroy_subtree(state, child);
        }
        retained.children.clear();
        retained.source.clear(); // its entries were just destroyed
        YGNodeSetContext(retained.node, &retained);
        YGNodeSetMeasureFunc(retained.node,
                             next == RetainedMeasure::Grid ? measure_grid : measure_text);
    }
    retained.measure = next;
}

RetainedNode* sync_node(RetainedTreeState& state, const LayoutInput& input, ParentFill parent_fill,
                        RetainedNode* hint = nullptr);

// The container half of `sync_node`: sync every child, order them by CSS `order`, and reconcile.
void sync_children(RetainedTreeState& state, RetainedNode& retained, const LayoutInput& input) {
    retained.desired.clear();
    std::size_t index = 0;
    for (const LayoutInput& child : input.children) {
        RetainedNode* const hint =
            index < retained.source.size() ? retained.source[index] : nullptr;
        RetainedNode* const synced = sync_node(state, child, retained.child_fill, hint);
        if (state.restart) {
            return;
        }
        if (index < retained.source.size()) {
            retained.source[index] = synced;
        } else {
            retained.source.push_back(synced);
        }
        ++index;
        retained.desired.push_back(synced);
    }
    retained.source.resize(index);
    // CSS `order` (stylesheet-v1 section 11, issue #213): ascending `order`, ties keeping source
    // order. A stable insertion sort, in place: `std::stable_sort` would allocate a scratch buffer
    // on the frame path, and a container's child count is small.
    for (std::size_t i = 1; i < retained.desired.size(); ++i) {
        RetainedNode* key = retained.desired[i];
        std::size_t j = i;
        while (j > 0 && retained.desired[j - 1]->order > key->order) {
            retained.desired[j] = retained.desired[j - 1];
            --j;
        }
        retained.desired[j] = key;
    }
    reconcile_children(state, retained);
}

RetainedNode* sync_node(RetainedTreeState& state, const LayoutInput& input, ParentFill parent_fill,
                        RetainedNode* hint) {
    if (state.restart) {
        return nullptr;
    }
    RetainedNode* retained = nullptr;
    // Ids are unique in `state.nodes`, so a hint carrying the input's id is the very node the map
    // would return.
    if (hint != nullptr && hint->id == input.id) {
        retained = hint;
    } else if (const auto found = state.nodes.find(input.id); found != state.nodes.end()) {
        retained = found->second.get();
    }
    if (retained != nullptr) {
        if (retained->visited == state.pass) {
            // Two input nodes share an id, so the id -> node map cannot represent this tree. The
            // pass is discarded rather than producing boxes for the wrong node.
            state.restart = true;
            return nullptr;
        }
        // The caller vouches (`LayoutInput::subtree_signature`) that nothing under this input
        // differs, in any field layout reads, from what this subtree was last synced from. The
        // style digest, text, wrap flag, child count and order are all inside that signature, so
        // the walk would find nothing to do. `parent_fill` comes from the parent, not the subtree.
        if (state.may_skip && input.subtree_signature != 0 &&
            retained->subtree_signature == input.subtree_signature &&
            retained->parent_fill == parent_fill) {
            retained->visited = state.pass;
            ++state.skipped_subtrees;
            return retained;
        }
    } else {
        auto created = std::make_unique<RetainedNode>();
        created->node = YGNodeNewWithConfig(unrounded_config());
        created->id = input.id;
        created->owner = &state;
        retained = created.get();
        state.nodes.emplace(input.id, std::move(created));
    }
    retained->visited = state.pass;

    if (retained->style_digest != style::layout_digest(input.style) ||
        retained->parent_fill != parent_fill) {
        apply_node_style(state, *retained, input, parent_fill);
    }

    bool text_changed = false;
    if (retained->text != input.text) {
        retained->text = input.text;
        text_changed = true;
    }
    if (retained->text_style.size_runs != input.text_runs) {
        retained->text_style.size_runs = input.text_runs;
        text_changed = true;
    }
    if (retained->text_style.first_line_indent != input.text_indent_px()) {
        retained->text_style.first_line_indent = input.text_indent_px();
        text_changed = true;
    }
    if (retained->text_wrap != input.text_wrap) {
        retained->text_wrap = input.text_wrap;
        text_changed = true;
    }
    if (text_changed) {
        invalidate_fit(*retained);
    }

    // How this node is measured, mirroring `build_tree`: a grid container is a measured leaf over
    // its own subtree, a node with text (or `field-sizing: content`) and no children is a measured
    // text leaf, and everything else is a container.
    RetainedMeasure next = RetainedMeasure::None;
    if (retained->grid) {
        next = RetainedMeasure::Grid;
    } else if ((!input.text.empty() || retained->sizes_to_content) && input.children.empty()) {
        next = RetainedMeasure::Text;
    }
    if (next != retained->measure) {
        set_measure(state, *retained, next);
    }

    if (retained->measure == RetainedMeasure::Grid) {
        // The grid engine walks the whole subtree, so the tree owns that subtree's input. Its
        // signature covers every longhand and every text the engine can read, so an unchanged
        // signature means the owned copy is still exact and nothing has to be re-measured.
        const std::uint64_t signature = layout_signature(input, state.viewport);
        if (retained->grid_input == nullptr || retained->grid_signature != signature) {
            if (retained->grid_input == nullptr) {
                retained->grid_input = std::make_unique<LayoutInput>();
            }
            *retained->grid_input = input;
            retained->grid_signature = signature;
            YGNodeMarkDirty(retained->node);
        }
        retained->subtree_signature = input.subtree_signature;
        return retained;
    }
    if (retained->measure == RetainedMeasure::Text) {
        if (text_changed) {
            YGNodeMarkDirty(retained->node);
        }
        retained->subtree_signature = input.subtree_signature;
        return retained;
    }

    sync_children(state, *retained, input);
    retained->subtree_signature = input.subtree_signature;
    return retained;
}

} // namespace

RetainedTree::RetainedTree()
    : state_(std::make_unique<RetainedTreeState>()) {
    state_->pristine = YGNodeNewWithConfig(unrounded_config());
}

RetainedTree::~RetainedTree() {
    if (state_ == nullptr) {
        return;
    }
    reset(*state_);
    if (state_->pristine != nullptr) {
        YGNodeFree(state_->pristine);
    }
}

RetainedTree::RetainedTree(RetainedTree&&) noexcept = default;

RetainedTree& RetainedTree::operator=(RetainedTree&& other) noexcept {
    if (this != &other) {
        if (state_ != nullptr) {
            reset(*state_);
            if (state_->pristine != nullptr) {
                YGNodeFree(state_->pristine);
            }
        }
        state_ = std::move(other.state_);
    }
    return *this;
}

LayoutResult RetainedTree::layout(const LayoutInput& root, const LayoutViewport& viewport,
                                  text::TextMeasureCache& cache) {
    LayoutResult result;
    layout_into(result, root, viewport, cache);
    return result;
}

void RetainedTree::layout_into(LayoutResult& result, const LayoutInput& root,
                               const LayoutViewport& viewport, text::TextMeasureCache& cache) {
    RetainedTreeState& state = *state_;
    state.cache = &cache;
    // A style applied last pass says nothing about this one: the viewport may have moved.
    state.applied.clear();
    // `apply_style` bakes `vw`/`vh`/`rem` into points and the page adjustments depend on the
    // viewport height, so a viewport change invalidates every applied style. The tree shape and the
    // text are still valid, so only the style pass repeats - not the tree.
    const bool everything_moved = !state.primed || state.viewport.dpi_scale != viewport.dpi_scale ||
                                  state.viewport.font_size != viewport.font_size;
    const bool size_moved =
        state.viewport.width != viewport.width || state.viewport.height != viewport.height;
    bool viewport_changed = everything_moved;
    if (everything_moved) {
        for (auto& entry : state.nodes) {
            entry.second->style_digest = 0;
        }
    } else if (size_moved) {
        // A size-only change reaches a style through a viewport unit and nothing else, so only the
        // nodes whose applied style read one are applied again; a window resize of an app without
        // `vw`/`vh` re-applies no style at all, and the unchanged subtrees can still be skipped.
        for (auto& entry : state.nodes) {
            if (entry.second->viewport_dependent) {
                entry.second->style_digest = 0;
                viewport_changed = true;
            }
        }
    }
    state.may_skip = !viewport_changed;
    state.viewport = viewport;
    state.primed = true;
    state.restart = false;
    ++state.pass;

    if (state.root != nullptr && state.root->id != root.id) {
        reset(state);
        state.primed = true;
        ++state.pass;
        ++state.rebuilds;
    }

    RetainedNode* retained_root = sync_node(state, root, ParentFill::None);
    if (state.restart || retained_root == nullptr) {
        reset(state);
        ++state.rebuilds;
        result = layout_cold(root, viewport, viewport.width, viewport.height, cache,
                             /*as_grid_item=*/false);
        state.collected_token = 0; // not built by the retained walk: nothing to patch next time
        return;
    }
    state.root = retained_root;

    // The root is a page (#611): viewport-wide up to `max-width`, centred, at least viewport tall.
    // The condition and the arguments mirror `layout_cold` exactly, so both paths hand Yoga the
    // same root style and the same owner size. Both adjustments are idempotent, and re-applying the
    // root's style above cleared them, so a frame that stops being a page cannot keep them.
    const bool page = viewport.width >= 0.0f && viewport.height >= 0.0f;
    if (page) {
        apply_block_auto_margin_fill(retained_root->node, true);
        apply_root_min_height(retained_root->node, viewport.height);
    }

    YGNodeCalculateLayout(retained_root->node, viewport.width < 0.0f ? YGUndefined : viewport.width,
                          page || viewport.height < 0.0f ? YGUndefined : viewport.height,
                          retained_root->rtl ? YGDirectionRTL : YGDirectionLTR);

    const float origin_x =
        page ? root_auto_margin_offset(retained_root->node, viewport.width) : 0.0f;
    const std::uint64_t generation = cache.generation();
    // The previous result is the base only if this tree wrote it, built it from the very shape it
    // has now, and the text cache has not been invalidated since: a fit fact can change without any
    // Yoga node being touched when it has.
    const bool patchable = result.token != 0 && result.token == state.collected_token &&
                           state.collected_epoch == state.structure_epoch &&
                           state.collected_generation == generation &&
                           result.subtree_boxes.size() == result.boxes.size() &&
                           !result.boxes.empty();
    if (patchable) {
        result.changed.clear();
        if (update_retained_boxes(*retained_root, origin_x, 0.0f, state, result, 0)) {
            result.changed_all = false;
            return;
        }
    }
    result.boxes.clear();
    result.changed.clear();
    result.subtree_boxes.clear();
    result.boxes.reserve(state.nodes.size());
    result.subtree_boxes.reserve(state.nodes.size());
    collect_retained_boxes(*retained_root, origin_x, 0.0f, state, result, 0);
    result.subtree_boxes.resize(result.boxes.size(), 1);
    result.changed_all = true;
    result.token = state.next_token++;
    state.collected_token = result.token;
    state.collected_epoch = state.structure_epoch;
    state.collected_generation = generation;
}

std::size_t RetainedTree::node_count() const {
    return state_ != nullptr ? state_->nodes.size() : 0;
}

std::size_t RetainedTree::style_applications() const {
    return state_ != nullptr ? state_->style_applications : 0;
}

std::size_t RetainedTree::style_template_hits() const {
    return state_ != nullptr ? state_->style_template_hits : 0;
}

std::size_t RetainedTree::rebuilds() const {
    return state_ != nullptr ? state_->rebuilds : 0;
}

std::size_t RetainedTree::skipped_subtrees() const {
    return state_ != nullptr ? state_->skipped_subtrees : 0;
}

} // namespace tessera::ui::layout::detail
