// SPDX-License-Identifier: MIT
//
// ADR-143 slice 2: the layout store. Creation and lookup, child splicing, the in-flow child
// iterator, the absolute-descendant count, and invalidation (what it clears and where it stops).

#include "layout_context_fakes.hpp"

namespace {

using namespace tessera::ui::layout::ctx;
using namespace tessera::ui::layout::ctx::fakes;

ContextKey some_key() {
    ContextInput input;
    input.avail.width = AvailableSpace::definite(10.0f);
    return make_key(input);
}

void create_find_destroy() {
    LayoutTree tree;
    LayoutNode* root = tree.create(1);
    check(root != nullptr && root->id == 1 && root->dirty, "a new node is dirty");
    check(tree.create(1) == nullptr, "a taken id is refused");
    check(tree.find(1) == root && tree.find(2) == nullptr, "lookup by id");
    tree.set_root(root);
    LayoutNode* a = make(tree, 2, ContextKind::Block);
    LayoutNode* b = make(tree, 3, ContextKind::Leaf);
    attach(tree, *root, *a);
    attach(tree, *a, *b);
    check(tree.node_count() == 3, "three nodes");
    check(b->parent == a && a->parent == root, "parent links set by splice");

    tree.destroy_subtree(*a);
    check(tree.node_count() == 1 && tree.find(2) == nullptr && tree.find(3) == nullptr,
          "destroying a node destroys its subtree");
    check(root->children.empty() && root->dirty, "the parent lost the child and is invalidated");
    tree.destroy_subtree(*root);
    check(tree.root() == nullptr && tree.node_count() == 0, "destroying the root clears it");
}

void splice() {
    LayoutTree tree;
    LayoutNode* root = make(tree, 1, ContextKind::Block);
    LayoutNode* n[6] = {};
    for (std::uint64_t i = 0; i < 6; ++i) {
        n[i] = make(tree, 10 + i, ContextKind::Leaf);
    }
    LayoutNode* initial[] = {n[0], n[1], n[2], n[3]};
    tree.splice_children(*root, 0, 0, std::span<LayoutNode* const>(initial));
    check(root->children.size() == 4 && root->children[2] == n[2], "inserted in order");

    LayoutNode* middle[] = {n[4], n[5]};
    tree.splice_children(*root, 1, 2, std::span<LayoutNode* const>(middle));
    check(root->children.size() == 4, "two out, two in");
    check(root->children[0] == n[0] && root->children[1] == n[4] && root->children[2] == n[5] &&
              root->children[3] == n[3],
          "replaced in place");
    check(tree.find(11) == nullptr && tree.find(12) == nullptr, "removed nodes are destroyed");
    check(n[4]->parent == root, "new children point at the parent");

    // A node that already has a parent is not moved.
    LayoutNode* other = make(tree, 99, ContextKind::Block);
    LayoutNode* stolen[] = {n[0]};
    tree.splice_children(*other, 0, 0, std::span<LayoutNode* const>(stolen));
    check(other->children.empty() && n[0]->parent == root, "a node never changes parent in place");
    // Out-of-range arguments clamp.
    tree.splice_children(*root, 99, 99, {});
    check(root->children.size() == 4, "clamped splice removes nothing");
}

void in_flow_iteration() {
    LayoutTree tree;
    LayoutNode* root = make(tree, 1, ContextKind::Block);
    ResolvedStyle absolute;
    absolute.position = Position::Absolute;
    ResolvedStyle fixed;
    fixed.position = Position::Fixed;
    ResolvedStyle relative;
    relative.position = Position::Relative;
    LayoutNode* kids[] = {make(tree, 2, ContextKind::Leaf, absolute),
                          make(tree, 3, ContextKind::Leaf), make(tree, 4, ContextKind::Leaf, fixed),
                          make(tree, 5, ContextKind::Leaf, relative),
                          make(tree, 6, ContextKind::Leaf, absolute)};
    tree.splice_children(*root, 0, 0, std::span<LayoutNode* const>(kids));
    std::uint64_t seen[8] = {};
    std::size_t count = 0;
    for (const LayoutNode& child : LayoutTree::in_flow_children(*root)) {
        seen[count++] = child.id;
    }
    check(count == 2 && seen[0] == 3 && seen[1] == 5,
          "absolute and fixed children are not in flow");
    LayoutNode* lonely = make(tree, 7, ContextKind::Block);
    check(LayoutTree::in_flow_children(*lonely).begin() ==
              LayoutTree::in_flow_children(*lonely).end(),
          "no children, empty range");
}

void absolute_count() {
    LayoutTree tree;
    LayoutNode* top = make(tree, 1, ContextKind::Block);
    LayoutNode* wrapper = make(tree, 2, ContextKind::Block);
    ResolvedStyle absolute;
    absolute.position = Position::Absolute;
    LayoutNode* abs_a = make(tree, 3, ContextKind::Leaf, absolute);
    LayoutNode* abs_b = make(tree, 4, ContextKind::Leaf, absolute);
    attach(tree, *wrapper, *abs_a);
    attach(tree, *wrapper, *abs_b);
    attach(tree, *top, *wrapper);
    check(wrapper->abs_below == 2 && top->abs_below == 2, "built bottom-up: counts add");

    ResolvedStyle relative;
    relative.position = Position::Relative;
    tree.set_style(*wrapper, ContextKind::Block, relative, 70);
    check(top->abs_below == 0 && wrapper->abs_below == 2,
          "a positioned node absorbs its descendants' count");
    tree.set_style(*wrapper, ContextKind::Block, ResolvedStyle{}, 71);
    check(top->abs_below == 2, "and gives it back when it stops being positioned");

    tree.set_style(*abs_a, ContextKind::Leaf, ResolvedStyle{}, 72);
    check(wrapper->abs_below == 1 && top->abs_below == 1,
          "an absolute node that goes in flow stops counting");
    tree.splice_children(*wrapper, 1, 1, {});
    check(wrapper->abs_below == 0 && top->abs_below == 0,
          "removing the last absolute node clears the counts");

    // A subtree arriving with a count brings it along.
    LayoutNode* branch = make(tree, 10, ContextKind::Block);
    LayoutNode* deep = make(tree, 11, ContextKind::Leaf, absolute);
    attach(tree, *branch, *deep);
    attach(tree, *top, *branch);
    check(top->abs_below == 1, "an attached subtree contributes its count");
    tree.destroy_subtree(*branch);
    check(top->abs_below == 0, "a destroyed one takes it back");
}

void invalidation() {
    LayoutTree tree;
    LayoutNode* r = make(tree, 1, ContextKind::Block);
    LayoutNode* a = make(tree, 2, ContextKind::Block);
    LayoutNode* b = make(tree, 3, ContextKind::Block);
    LayoutNode* c = make(tree, 4, ContextKind::Leaf);
    attach(tree, *r, *a);
    attach(tree, *a, *b);
    attach(tree, *b, *c);
    for (LayoutNode* n : {r, a, b, c}) {
        n->dirty = false;
        n->child_dirty = false;
        n->cache.store(some_key(), RunMode::PerformLayout, ContextOutput{});
    }
    tree.invalidate(*c);
    check(c->dirty && c->cache.empty(), "the node is dirty and its cache is cleared");
    check(b->child_dirty && a->child_dirty && r->child_dirty, "ancestors are marked child-dirty");
    check(!b->dirty && b->cache.has_final() && r->cache.has_final(),
          "ancestors keep their caches (the size-stable rule may reuse them)");

    // The climb does not stop at an already marked ancestor: that ancestor may hold
    // measurements stored after the edit that marked it first, so it is marked and cleared too.
    r->child_dirty = false;
    tree.invalidate(*c);
    check(r->child_dirty, "an already marked ancestor is marked and cleared again");

    // A digest that did not change does not invalidate; one that did, does.
    for (LayoutNode* n : {r, a, b, c}) {
        n->dirty = false;
        n->child_dirty = false;
    }
    c->cache.store(some_key(), RunMode::PerformLayout, ContextOutput{});
    tree.set_style(*c, ContextKind::Leaf, ResolvedStyle{}, c->style_digest);
    check(!c->dirty && c->cache.has_final(), "same digest: nothing happens");
    tree.set_style(*c, ContextKind::Leaf, ResolvedStyle{}, c->style_digest + 1);
    check(c->dirty && c->cache.empty() && r->child_dirty, "new digest: invalidated");
}

void counters_reset() {
    ContextCounters counters;
    counters.dispatched = 5;
    counters.computed[kind_index(ContextKind::Flex)] = 2;
    check(counters.total(counters.computed) == 2, "total sums the kinds");
    counters.reset();
    check(counters.dispatched == 0 && counters.total(counters.computed) == 0,
          "reset zeroes everything");
}

} // namespace

int main() {
    create_find_destroy();
    splice();
    in_flow_iteration();
    absolute_count();
    invalidation();
    counters_reset();
    if (failures() == 0) {
        tessera::testing::out() << "layout_context_tree: ok\n";
    }
    return failures() == 0 ? 0 : 1;
}
