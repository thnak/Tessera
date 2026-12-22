// SPDX-License-Identifier: MIT
//
// ADR-143 slice 2: the dispatcher against test doubles. Hidden nodes, the cache (hits, misses,
// the counters), dirty integration, and absolute positioning done once for every context.

#include "layout_context_fakes.hpp"

#include <array>

namespace {

using namespace tessera::ui::layout::ctx;
using namespace tessera::ui::layout::ctx::fakes;

struct Scene {
    LayoutTree tree;
    LayoutNode* root = nullptr;
    LayoutNode* a = nullptr;
    LayoutNode* b = nullptr;
    LayoutNode* c = nullptr;

    // root (block) with three 10 by 10 leaves.
    Scene() {
        install(tree);
        calls() = CallCounts{};
        root = make(tree, 1, ContextKind::Block);
        tree.set_root(root);
        a = make(tree, 2, ContextKind::Leaf);
        b = make(tree, 3, ContextKind::Leaf);
        c = make(tree, 4, ContextKind::Leaf);
        attach(tree, *root, *a);
        attach(tree, *root, *b);
        attach(tree, *root, *c);
    }
};

void counters_and_hits() {
    Scene s;
    const ContextOutput first = compute_child_layout(s.tree, *s.root, perform_fit());
    check(first.size == Size{10.0f, 30.0f}, "the stack of three leaves");
    check(s.b->layout.position == Point{0.0f, 10.0f}, "second leaf placed below the first");
    check(s.root->layout.size == first.size, "the dispatcher stores the layout size");
    ContextCounters& counters = s.tree.counters();
    check(counters.dispatched == 4, "four dispatches");
    check(counters.computed[kind_index(ContextKind::Block)] == 1 &&
              counters.computed[kind_index(ContextKind::Leaf)] == 3,
          "computed per kind");
    check(counters.total(counters.cache_hit) == 0, "no hits on a cold pass");

    counters.reset();
    const ContextOutput again = compute_child_layout(s.tree, *s.root, perform_fit());
    check(again == first, "the same answer from the cache");
    check(counters.dispatched == 1 && counters.cache_hit[kind_index(ContextKind::Block)] == 1,
          "a clean frame is one dispatch and one hit");
    check(counters.total(counters.computed) == 0 && counters.total(counters.measured) == 0,
          "a clean frame runs no context");
    check(calls().stack == 1 && calls().leaf == 3, "the doubles were not called again");

    // A layout answers a measure with the same key.
    ContextInput measure = perform_fit();
    measure.mode = RunMode::ComputeSize;
    check(compute_child_layout(s.tree, *s.root, measure) == first, "a layout answers a measure");
    check(calls().stack == 1, "without running the context");

    // Another available width is another key: measured, then cached as a measure.
    measure.avail.width = AvailableSpace::definite(80.0f);
    counters.reset();
    const ContextOutput measured = compute_child_layout(s.tree, *s.root, measure);
    check(counters.measured[kind_index(ContextKind::Block)] == 1,
          "a different key runs the context");
    check(measured.size == Size{10.0f, 30.0f}, "measured size");
    const int stack_after = calls().stack;
    check(compute_child_layout(s.tree, *s.root, measure) == measured &&
              calls().stack == stack_after,
          "and is then answered from a measure slot");
    // A measure never answers a layout.
    ContextInput layout_80 = measure;
    layout_80.mode = RunMode::PerformLayout;
    (void)compute_child_layout(s.tree, *s.root, layout_80);
    check(calls().stack == stack_after + 1, "a measure result does not answer a layout");
}

void dirty_integration() {
    Scene s;
    (void)compute_child_layout(s.tree, *s.root, perform_fit());
    check(!s.root->dirty && !s.root->child_dirty && !s.b->dirty, "clean after a full layout");

    ResolvedStyle tall;
    tall.height = 30.0f;
    s.tree.set_style(*s.b, ContextKind::Leaf, tall, 777);
    check(s.b->dirty && s.root->child_dirty && !s.a->dirty,
          "the edit marks the node and its ancestors");

    s.tree.counters().reset();
    calls() = CallCounts{};
    const ContextOutput out = compute_child_layout(s.tree, *s.root, perform_fit());
    check(out.size == Size{10.0f, 50.0f}, "the new height reaches the parent");
    check(calls().leaf == 1, "only the edited leaf is computed again");
    check(s.tree.counters().cache_hit[kind_index(ContextKind::Leaf)] == 2,
          "the clean siblings hit");
    check(!s.root->child_dirty && !s.b->dirty, "marks cleared by the full layout");
    check(s.c->layout.position == Point{0.0f, 40.0f}, "the sibling after it moved");

    (void)compute_child_layout(s.tree, *s.root, perform_fit());
    check(calls().stack == 1, "a clean frame after that is a hit");

    // A child-dirty node is not answered from its final layout slot, but a measurement stored
    // after the invalidate is exact (the invalidate cleared every ancestor's measurement), so the
    // second identical measure in the pass is a cache hit.
    s.tree.invalidate(*s.a);
    ContextInput measure = perform_fit();
    measure.mode = RunMode::ComputeSize;
    measure.avail.width = AvailableSpace::definite(60.0f);
    const int stack_before = calls().stack;
    (void)compute_child_layout(s.tree, *s.root, measure);
    (void)compute_child_layout(s.tree, *s.root, measure);
    check(calls().stack == stack_before + 1,
          "a child-dirty node's repeated measure in one pass is cached");
    check(s.root->child_dirty, "a measure does not clear the mark");
    (void)compute_child_layout(s.tree, *s.root, perform_fit());
    check(!s.root->child_dirty, "a layout does");
    check(s.root->cache.measure_count() == 0, "stale measure results were dropped by the layout");
}

void viewport_change() {
    Scene s;
    (void)compute_child_layout(s.tree, *s.root, perform_fit());
    s.tree.set_viewport(Size{800.0f, 600.0f});
    check(s.root->dirty && s.a->dirty && s.root->cache.empty(),
          "a viewport change invalidates every node");
    calls() = CallCounts{};
    (void)compute_child_layout(s.tree, *s.root, perform_fit());
    check(calls().leaf == 3 && calls().stack == 1, "and everything is computed again");
    s.tree.set_viewport(Size{800.0f, 600.0f});
    check(!s.root->dirty, "the same viewport changes nothing");
}

void hidden_nodes() {
    Scene s;
    // Give the leaves a real layout under a visible wrapper first.
    LayoutNode* wrapper = make(s.tree, 10, ContextKind::Block);
    LayoutNode* inner = make(s.tree, 11, ContextKind::Leaf);
    ResolvedStyle big;
    big.width = 20.0f;
    big.height = 20.0f;
    s.tree.set_style(*inner, ContextKind::Leaf, big, 5000);
    attach(s.tree, *wrapper, *inner);
    attach(s.tree, *s.root, *wrapper);
    (void)compute_child_layout(s.tree, *s.root, perform_fit());
    check(inner->layout.size == Size{20.0f, 20.0f}, "laid out while visible");

    s.tree.set_style(*wrapper, ContextKind::Hidden, ResolvedStyle{}, 5001);
    s.tree.counters().reset();
    const ContextOutput out = compute_child_layout(s.tree, *s.root, perform_fit());
    check(out.size == Size{10.0f, 30.0f}, "a hidden child adds nothing to the stack");
    check(wrapper->layout.size == Size{} && inner->layout.size == Size{},
          "hidden and its subtree are zero boxes");
    check(inner->layout.position == Point{}, "at the origin");
    check(s.tree.counters().cache_hit[kind_index(ContextKind::Hidden)] == 1,
          "hidden is always a hit");
    check(s.tree.counters().computed[kind_index(ContextKind::Hidden)] == 0, "and never computed");
    check(wrapper->zeroed, "the subtree is marked zeroed");

    // The second pass does not walk the subtree again.
    inner->layout.size = Size{5.0f, 5.0f};
    s.tree.invalidate(*s.a);
    (void)compute_child_layout(s.tree, *s.root, perform_fit());
    check(inner->layout.size == Size{5.0f, 5.0f}, "a zeroed subtree is not walked again");

    // A measure of a hidden node is a zero size and touches nothing.
    ContextInput measure = perform_fit();
    measure.mode = RunMode::ComputeSize;
    check(compute_child_layout(s.tree, *wrapper, measure).size == Size{}, "hidden measures zero");

    // Shown again: the subtree is laid out, not answered from a stale cache.
    calls() = CallCounts{};
    s.tree.set_style(*wrapper, ContextKind::Block, ResolvedStyle{}, 5002);
    const ContextOutput shown = compute_child_layout(s.tree, *s.root, perform_fit());
    check(shown.size == Size{20.0f, 50.0f}, "shown again");
    check(inner->layout.size == Size{20.0f, 20.0f} && calls().leaf >= 1,
          "the inner leaf was computed again");
}

LayoutNode* abs_node(Scene& s, std::uint64_t id, Position position, const ResolvedStyle& base) {
    ResolvedStyle style = base;
    style.position = position;
    return make(s.tree, id, ContextKind::Leaf, style);
}

void absolute_positioning() {
    Scene s;
    ResolvedStyle root_style;
    root_style.border = Edges{3.0f, 3.0f, 3.0f, 3.0f};
    root_style.padding = Edges{4.0f, 4.0f, 4.0f, 4.0f};
    s.tree.set_style(*s.root, ContextKind::Block, root_style, 9000);

    ResolvedStyle left_top;
    left_top.inset_left = 10.0f;
    left_top.inset_top = 20.0f;
    left_top.width = 30.0f;
    left_top.height = 40.0f;
    LayoutNode* x = abs_node(s, 20, Position::Absolute, left_top);
    ResolvedStyle right_bottom;
    right_bottom.inset_right = 5.0f;
    right_bottom.inset_bottom = 6.0f;
    right_bottom.width = 20.0f;
    right_bottom.height = 20.0f;
    LayoutNode* y = abs_node(s, 21, Position::Fixed, right_bottom);
    ResolvedStyle stretch;
    stretch.inset_left = 10.0f;
    stretch.inset_right = 10.0f;
    stretch.inset_top = 0.0f;
    LayoutNode* z = abs_node(s, 22, Position::Absolute, stretch);
    ResolvedStyle no_inset;
    no_inset.margin = Edges{1.0f, 2.0f, 0.0f, 0.0f};
    LayoutNode* st = abs_node(s, 23, Position::Absolute, no_inset);
    for (LayoutNode* n : {x, y, z, st}) {
        attach(s.tree, *s.root, *n);
    }
    check(s.root->abs_below == 4, "four absolute nodes counted");

    const ContextOutput out = compute_child_layout(s.tree, *s.root, perform(200.0f, 100.0f));
    check(out.size == Size{200.0f, 100.0f}, "absolute children are out of the stack");
    check(s.c->layout.position == Point{0.0f, 20.0f}, "in-flow placement is unaffected");
    // The containing block is the padding box: inside the 3 px border.
    check(x->layout.position == Point{13.0f, 23.0f} && x->layout.size == Size{30.0f, 40.0f},
          "left and top from the padding box");
    check(y->layout.size == Size{20.0f, 20.0f} && y->layout.position == Point{172.0f, 71.0f},
          "right and bottom against the padding box");
    check(z->layout.size == Size{174.0f, 10.0f} && z->layout.position == Point{13.0f, 3.0f},
          "two insets give the width; the height falls back to the context");
    check(st->layout.position == Point{8.0f, 9.0f}, "no insets: parent content origin plus margin");
    // ADR-143 slice 3 aligns absolute sizing with the old engine's layoutAbsoluteChild: a child
    // missing a definite dimension is measured once and then laid out, so the two auto-sized
    // children cost two dispatches each (the fixed-size ones one).
    check(s.tree.counters().dispatched == 4 + 6,
          "absolute children were dispatched for measure and layout");

    // The same pass again is a hit and places nothing twice.
    s.tree.counters().reset();
    (void)compute_child_layout(s.tree, *s.root, perform(200.0f, 100.0f));
    check(s.tree.counters().dispatched == 1, "a clean frame does not visit absolute children");
}

// CSS 2.2 section 10.3.7: with an auto width and only one inset the box is shrink-to-fit, so
// `right` puts the content at the edge instead of stretching it over the containing block.
void absolute_shrinks_to_fit() {
    Scene s;
    ResolvedStyle corner;
    corner.inset_right = 5.0f;
    corner.inset_top = 0.0f;
    LayoutNode* badge = abs_node(s, 25, Position::Absolute, corner);
    attach(s.tree, *s.root, *badge);
    (void)compute_child_layout(s.tree, *s.root, perform(200.0f, 100.0f));
    check(badge->layout.size == Size{10.0f, 10.0f}, "an auto width is the content's");
    check(badge->layout.position == Point{185.0f, 0.0f}, "the right edge keeps its inset");
}

void absolute_through_static_and_positioned() {
    Scene s;
    LayoutNode* wrapper = make(s.tree, 30, ContextKind::Block);
    ResolvedStyle corner;
    corner.inset_left = 0.0f;
    corner.inset_top = 0.0f;
    corner.width = 5.0f;
    corner.height = 5.0f;
    LayoutNode* z = abs_node(s, 31, Position::Absolute, corner);
    attach(s.tree, *wrapper, *z);
    LayoutNode* filler = make(s.tree, 32, ContextKind::Leaf);
    attach(s.tree, *wrapper, *filler);
    attach(s.tree, *s.root, *wrapper);
    check(s.root->abs_below == 1 && wrapper->abs_below == 1,
          "a static wrapper passes the count up");

    (void)compute_child_layout(s.tree, *s.root, perform(100.0f, 100.0f));
    // The wrapper sits below the three leaves (y = 30); z is placed against the root's padding box,
    // so relative to its parent it is at minus the wrapper's origin.
    check(wrapper->layout.position == Point{0.0f, 30.0f}, "wrapper placed after the leaves");
    check(z->layout.position == Point{0.0f, -30.0f} && z->layout.size == Size{5.0f, 5.0f},
          "against the root, expressed in the wrapper's coordinates");

    // Positioned wrapper: it claims the absolute child and resolves it against its own padding box.
    ResolvedStyle positioned;
    positioned.position = Position::Relative;
    positioned.border = Edges{2.0f, 2.0f, 2.0f, 2.0f};
    s.tree.set_style(*wrapper, ContextKind::Block, positioned, 6000);
    check(s.root->abs_below == 0 && wrapper->abs_below == 1,
          "a positioned wrapper absorbs the count");
    (void)compute_child_layout(s.tree, *s.root, perform(100.0f, 100.0f));
    check(z->layout.position == Point{2.0f, 2.0f}, "against the positioned wrapper's padding box");
}

void wide_clean_node_keeps_many_measurements() {
    // The regression the measure cache's sixteen slots exist for (ADR-143 section 13): a clean
    // wide container is probed with more constraints than the two inline measure slots hold while
    // an ancestor is laid out. Six slots evicted in rotation and re-ran the whole container every
    // pass; sixteen (the old vendored engine's `MaxCachedMeasurements`) answers every probe.
    LayoutTree tree;
    install(tree);
    calls() = CallCounts{};
    LayoutNode* const wide = make(tree, 1, ContextKind::Block);
    tree.set_root(wide);
    for (std::uint64_t i = 0; i < 20; ++i) {
        LayoutNode* const leaf = make(tree, 100 + i, ContextKind::Leaf);
        attach(tree, *wide, *leaf);
    }
    (void)compute_child_layout(tree, *wide, perform_fit());

    std::array<ContextInput, 9> probes;
    for (std::size_t i = 0; i < probes.size(); ++i) {
        probes[i] = perform_fit();
        probes[i].mode = RunMode::ComputeSize;
        probes[i].avail.width = AvailableSpace::definite(40.0f + static_cast<float>(i) * 10.0f);
    }
    for (const ContextInput& probe : probes) {
        (void)compute_child_layout(tree, *wide, probe);
    }
    check(tree.counters().total(tree.counters().measured) > 0, "the probes measured the wide node");
    tree.counters().reset();
    calls() = CallCounts{};
    for (const ContextInput& probe : probes) {
        (void)compute_child_layout(tree, *wide, probe);
    }
    check(tree.counters().total(tree.counters().measured) == 0,
          "nine constraints do not evict each other");
    check(tree.counters().total(tree.counters().cache_hit) == probes.size(),
          "every probe is a cache hit");
    check(calls().stack == 0, "the clean wide node is not recomputed");
}

} // namespace

int main() {
    counters_and_hits();
    dirty_integration();
    viewport_change();
    hidden_nodes();
    absolute_positioning();
    absolute_shrinks_to_fit();
    absolute_through_static_and_positioned();
    wide_clean_node_keeps_many_measurements();
    if (failures() == 0) {
        tessera::testing::out() << "layout_context_dispatch: ok\n";
    }
    return failures() == 0 ? 0 : 1;
}
