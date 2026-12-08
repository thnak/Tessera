// SPDX-License-Identifier: MIT
//
// Tidy tree layout (chart_tree_layout.hpp): exact small cases, the drawing rules (parent centred,
// no overlap, mirror symmetry, identical subtrees drawn identically), the four directions,
// collapsed subtrees, error statuses and trees of 100,000 nodes (deep, wide and random) that would
// not finish with a recursive or quadratic layout.

#include "chart_fill_support.hpp"
#include "tessera/ui/chart/chart_tree_layout.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <vector>

namespace {

using namespace tessera::ui::chart;
using namespace tessera::test::chart_fill;
using tessera::rendering::rhi::Rect;

struct Tree {
    std::vector<std::int32_t> parent;
    std::vector<TreeNodeSize> size;
    std::vector<std::uint8_t> collapsed;

    std::int32_t add(std::int32_t p, float w = 100.0f, float h = 40.0f) {
        parent.push_back(p);
        size.push_back({w, h});
        return static_cast<std::int32_t>(parent.size() - 1);
    }
    [[nodiscard]] TreeLayoutResult run(TreeLayoutOptions o = {}) const {
        return layout_tree(parent, size, collapsed, o);
    }
};

struct Lcg {
    std::uint64_t s;
    std::uint32_t next() {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<std::uint32_t>(s >> 33);
    }
};

// A random tree where every node's parent has a smaller index; sizes vary.
Tree random_tree(std::size_t n, std::uint64_t seed, std::uint32_t fanout_window = 0) {
    Lcg rng{seed};
    Tree t;
    t.add(kTreeNoParent, 80.0f, 30.0f);
    for (std::size_t i = 1; i < n; ++i) {
        std::uint32_t lo = 0;
        if (fanout_window != 0 && i > fanout_window) {
            lo = static_cast<std::uint32_t>(i) - fanout_window;
        }
        const std::uint32_t p = lo + rng.next() % (static_cast<std::uint32_t>(i) - lo);
        t.add(static_cast<std::int32_t>(p), 20.0f + static_cast<float>(rng.next() % 90),
              10.0f + static_cast<float>(rng.next() % 40));
    }
    return t;
}

bool overlaps(const Rect& a, const Rect& b, float eps = 1e-3f) {
    return a.x < b.right() - eps && b.x < a.right() - eps && a.y < b.bottom() - eps &&
           b.y < a.bottom() - eps;
}

// Neighbours of one level keep at least 'gap' between their boxes.
bool level_gaps_hold(const Tree& t, const TreeLayoutResult& r, float gap) {
    // Rects are floats: allow the rounding of coordinates as large as the bounds.
    const float eps = 1e-3f + r.bounds.width * 3e-7f;
    std::vector<std::size_t> idx(t.parent.size());
    std::iota(idx.begin(), idx.end(), std::size_t{0});
    std::ranges::sort(idx, [&](std::size_t a, std::size_t b) {
        if (r.level[a] != r.level[b]) {
            return r.level[a] < r.level[b];
        }
        return r.rects[a].x < r.rects[b].x;
    });
    for (std::size_t k = 1; k < idx.size(); ++k) {
        const std::size_t a = idx[k - 1];
        const std::size_t b = idx[k];
        if (r.visible[a] == 0 || r.visible[b] == 0 || r.level[a] != r.level[b]) {
            continue;
        }
        if (r.rects[b].x - r.rects[a].right() < gap - eps) {
            return false;
        }
    }
    return true;
}

void exact_small() {
    Tree t;
    const auto root = t.add(kTreeNoParent);
    t.add(root);
    t.add(root);
    t.add(root);
    const TreeLayoutResult r = t.run();
    expect(r.ok() && r.visible_count == 4, "a root with three leaves lays out");
    expect(near(r.rects[1].x, 0) && near(r.rects[2].x, 116) && near(r.rects[3].x, 232),
           "leaf siblings sit one node plus the sibling gap apart");
    expect(near(r.rects[0].x, 116) && near(r.rects[0].y, 0),
           "the parent is centred over the children");
    expect(near(r.rects[1].y, 88), "the child level is one node height plus the level gap down");
    expect(near(r.bounds.width, 332) && near(r.bounds.height, 128), "bounds cover the rects");

    TreeLayoutOptions o;
    o.sibling_gap = 4.0f;
    o.level_gap = 10.0f;
    const TreeLayoutResult g = t.run(o);
    expect(near(g.rects[2].x - g.rects[1].right(), 4) && near(g.rects[1].y, 50),
           "gaps are options");

    Tree one;
    one.add(kTreeNoParent, 30, 20);
    const TreeLayoutResult s = one.run();
    expect(s.ok() && near(s.rects[0].x, 0) && near(s.bounds.width, 30), "a single node");

    // Variable sizes: the wide node pushes its neighbour; centres stay on the midpoint rule.
    Tree v;
    const auto vr = v.add(kTreeNoParent, 50, 20);
    v.add(vr, 200, 20);
    v.add(vr, 40, 60);
    const TreeLayoutResult vl = v.run();
    expect(near(vl.rects[2].x - vl.rects[1].right(), 16), "variable widths keep the gap");
    expect(near(vl.rects[1].y + vl.rects[1].height * 0.5, vl.rects[2].y + vl.rects[2].height * 0.5),
           "nodes of one level are centred in the band");
}

void drawing_rules() {
    const Tree t = random_tree(300, 7);
    const TreeLayoutResult r = t.run();
    expect(r.ok(), "random tree lays out");
    bool overlap = false;
    for (std::size_t a = 0; a < t.parent.size() && !overlap; ++a) {
        for (std::size_t b = a + 1; b < t.parent.size(); ++b) {
            if (overlaps(r.rects[a], r.rects[b])) {
                overlap = true;
                break;
            }
        }
    }
    expect(!overlap, "no two nodes overlap");
    expect(level_gaps_hold(t, r, 16.0f), "neighbours of a level keep the sibling gap");

    // The parent is centred on its first and last child.
    std::vector<std::int32_t> first(t.parent.size(), -1);
    std::vector<std::int32_t> last(t.parent.size(), -1);
    for (std::size_t i = 0; i < t.parent.size(); ++i) {
        if (t.parent[i] >= 0) {
            const auto p = static_cast<std::size_t>(t.parent[i]);
            if (first[p] < 0) {
                first[p] = static_cast<std::int32_t>(i);
            }
            last[p] = static_cast<std::int32_t>(i);
        }
    }
    bool centred = true;
    for (std::size_t p = 0; p < t.parent.size(); ++p) {
        if (first[p] < 0) {
            continue;
        }
        const Rect& a = r.rects[static_cast<std::size_t>(first[p])];
        const Rect& b = r.rects[static_cast<std::size_t>(last[p])];
        const double mid = (a.x + a.width * 0.5 + b.x + b.width * 0.5) * 0.5;
        centred = centred && near(mid, r.rects[p].x + r.rects[p].width * 0.5, 0.01);
    }
    expect(centred, "every parent is centred over its first and last child");
    expect(r.level[0] == 0 && r.rects[0].y == 0.0f,
           "the root is on level 0 at the start of the depth axis");
}

void mirror_symmetry() {
    const Tree t = random_tree(250, 11);
    // Mirror: reverse every sibling list by relabelling children in reverse order.
    const std::size_t n = t.parent.size();
    std::vector<std::vector<std::size_t>> kids(n);
    for (std::size_t i = 1; i < n; ++i) {
        kids[static_cast<std::size_t>(t.parent[i])].push_back(i);
    }
    Tree m;
    std::vector<std::size_t> map(n);
    std::vector<std::size_t> queue{0};
    map[0] = static_cast<std::size_t>(m.add(kTreeNoParent, t.size[0].width, t.size[0].height));
    for (std::size_t head = 0; head < queue.size(); ++head) {
        const std::size_t v = queue[head];
        for (auto it = kids[v].rbegin(); it != kids[v].rend(); ++it) {
            map[*it] = static_cast<std::size_t>(
                m.add(static_cast<std::int32_t>(map[v]), t.size[*it].width, t.size[*it].height));
            queue.push_back(*it);
        }
    }
    const TreeLayoutResult a = t.run();
    const TreeLayoutResult b = m.run();
    bool mirrored = near(a.bounds.width, b.bounds.width, 0.01);
    for (std::size_t i = 0; i < n && mirrored; ++i) {
        const Rect& ra = a.rects[i];
        const Rect& rb = b.rects[map[i]];
        mirrored = near(rb.x, a.bounds.width - ra.x - ra.width, 0.01) && near(rb.y, ra.y, 0.01);
    }
    expect(mirrored, "reversing the sibling order mirrors the drawing");
}

void identical_subtrees() {
    Tree t;
    const auto root = t.add(kTreeNoParent);
    const auto a = t.add(root);
    const auto b = t.add(root);
    for (const auto s : {a, b}) {
        const auto m = t.add(s);
        t.add(m);
        t.add(m);
        t.add(s, 60, 20);
    }
    const TreeLayoutResult r = t.run();
    const auto rel = [&](std::int32_t node, std::int32_t sub) {
        return r.rects[static_cast<std::size_t>(node)].x - r.rects[static_cast<std::size_t>(sub)].x;
    };
    // Subtree a holds nodes 3..6 and b holds 7..10, in the same order.
    bool same = true;
    for (int k = 0; k < 4; ++k) {
        same = same && near(rel(3 + k, a), rel(7 + k, b)) &&
               near(r.rects[static_cast<std::size_t>(3 + k)].y,
                    r.rects[static_cast<std::size_t>(7 + k)].y);
    }
    expect(same, "identical subtrees are drawn identically");
}

void directions() {
    Tree t;
    const auto root = t.add(kTreeNoParent, 50, 50);
    const auto a = t.add(root, 50, 50);
    t.add(root, 50, 50);
    t.add(a, 50, 50);
    t.add(a, 50, 50);
    TreeLayoutOptions o;
    const TreeLayoutResult ttb = t.run(o);
    o.direction = TreeDirection::BottomToTop;
    const TreeLayoutResult btt = t.run(o);
    o.direction = TreeDirection::LeftToRight;
    const TreeLayoutResult ltr = t.run(o);
    o.direction = TreeDirection::RightToLeft;
    const TreeLayoutResult rtl = t.run(o);
    bool ok = true;
    for (std::size_t i = 0; i < t.parent.size(); ++i) {
        const Rect& p = ttb.rects[i];
        ok = ok && near(btt.rects[i].x, p.x) &&
             near(btt.rects[i].y, ttb.bounds.height - p.y - p.height);
        ok = ok && near(ltr.rects[i].x, p.y) && near(ltr.rects[i].y, p.x);
        ok = ok && near(rtl.rects[i].x, ttb.bounds.height - p.y - p.height) &&
             near(rtl.rects[i].y, p.x);
    }
    expect(ok, "four directions are the transposed and mirrored top-to-bottom drawing");
    expect(near(ltr.bounds.width, ttb.bounds.height) && near(ltr.bounds.height, ttb.bounds.width),
           "left-to-right bounds swap axes");

    // Non-square nodes: the depth axis uses the extent along it.
    Tree w;
    const auto wr = w.add(kTreeNoParent, 100, 20);
    w.add(wr, 100, 20);
    TreeLayoutOptions lo;
    lo.direction = TreeDirection::LeftToRight;
    const TreeLayoutResult wl = w.run(lo);
    expect(near(wl.rects[1].x, 100 + 48), "left-to-right levels advance by the node width");
}

void collapsed_subtrees() {
    Tree t = random_tree(120, 3);
    t.collapsed.assign(t.parent.size(), 0);
    t.collapsed[1] = 1;
    t.collapsed[5] = 1;
    const TreeLayoutResult r = t.run();
    expect(r.ok(), "collapsed tree lays out");
    std::vector<std::uint8_t> hidden(t.parent.size(), 0);
    for (std::size_t i = 1; i < t.parent.size(); ++i) {
        const auto p = static_cast<std::size_t>(t.parent[i]);
        hidden[i] = (hidden[p] != 0 || t.collapsed[p] != 0) ? 1 : 0;
    }
    bool flags = true;
    std::size_t shown = 0;
    for (std::size_t i = 0; i < t.parent.size(); ++i) {
        flags = flags && (r.visible[i] != 0) == (hidden[i] == 0);
        shown += hidden[i] == 0 ? 1 : 0;
    }
    expect(flags && r.visible_count == shown, "descendants of a collapsed node are hidden");

    // Hidden nodes sit centred on their nearest visible ancestor.
    bool anchored = true;
    for (std::size_t i = 1; i < t.parent.size(); ++i) {
        if (hidden[i] == 0) {
            continue;
        }
        std::size_t a = i;
        while (hidden[a] != 0) {
            a = static_cast<std::size_t>(t.parent[a]);
        }
        const Rect& ra = r.rects[a];
        const Rect& ri = r.rects[i];
        anchored = anchored && near(ri.x + ri.width * 0.5, ra.x + ra.width * 0.5, 0.01) &&
                   near(ri.y + ri.height * 0.5, ra.y + ra.height * 0.5, 0.01);
    }
    expect(anchored, "hidden nodes collapse onto their visible ancestor");

    // The visible part equals the layout of the tree with the hidden nodes removed.
    Tree cut;
    std::vector<std::int32_t> map(t.parent.size(), -1);
    for (std::size_t i = 0; i < t.parent.size(); ++i) {
        if (hidden[i] == 0) {
            map[i] = cut.add(t.parent[i] < 0 ? kTreeNoParent
                                             : map[static_cast<std::size_t>(t.parent[i])],
                             t.size[i].width, t.size[i].height);
        }
    }
    const TreeLayoutResult c = cut.run();
    bool equal = true;
    for (std::size_t i = 0; i < t.parent.size(); ++i) {
        if (map[i] >= 0) {
            const Rect& x = r.rects[i];
            const Rect& y = c.rects[static_cast<std::size_t>(map[i])];
            equal = equal && near(x.x, y.x, 0.01) && near(x.y, y.y, 0.01);
        }
    }
    expect(equal, "a collapsed subtree lays out like a leaf");
}

void statuses() {
    Tree t;
    expect(t.run().status == TreeLayoutStatus::Empty, "no nodes is Empty");
    t.add(kTreeNoParent);
    t.add(kTreeNoParent);
    expect(t.run().status == TreeLayoutStatus::MultipleRoots, "two roots");
    Tree c;
    c.add(1);
    c.add(0);
    expect(c.run().status == TreeLayoutStatus::NoRoot, "a cycle without a root has no root");
    Tree d;
    d.add(kTreeNoParent);
    d.add(2);
    d.add(1);
    expect(d.run().status == TreeLayoutStatus::Unreachable,
           "a cycle beside the root is unreachable");
    Tree b;
    b.add(kTreeNoParent);
    b.add(7);
    expect(b.run().status == TreeLayoutStatus::BadParent, "a parent out of range");
    Tree s;
    s.add(kTreeNoParent);
    s.size.clear();
    expect(s.run().status == TreeLayoutStatus::SizeMismatch, "sizes must match the nodes");
    const TreeLayoutResult bad = d.run();
    expect(!bad.ok() && bad.rects.empty(), "a failed layout returns no rects");
}

void large_trees() {
    constexpr std::size_t kN = 100000;
    Tree chain;
    chain.add(kTreeNoParent, 50, 20);
    for (std::size_t i = 1; i < kN; ++i) {
        chain.add(static_cast<std::int32_t>(i - 1), 50, 20);
    }
    const TreeLayoutResult c = chain.run();
    expect(c.ok() && near(c.bounds.width, 50) &&
               near(c.bounds.height, kN * 20.0 + (kN - 1) * 48.0, 1.0),
           "a 100,000 deep chain lays out in a column");

    Tree wide;
    wide.add(kTreeNoParent, 50, 20);
    for (std::size_t i = 1; i < kN; ++i) {
        wide.add(0, 50, 20);
    }
    const TreeLayoutResult w = wide.run();
    expect(w.ok() && near(w.bounds.width, (kN - 1) * 66.0 - 16.0, 1.0),
           "a 100,000 wide fan lays out");
    expect(level_gaps_hold(wide, w, 16.0f), "the fan keeps its gaps");

    Tree bin;
    bin.add(kTreeNoParent, 40, 20);
    for (std::size_t i = 1; i < kN; ++i) {
        bin.add(static_cast<std::int32_t>((i - 1) / 2), 40, 20);
    }
    const TreeLayoutResult b = bin.run();
    expect(b.ok() && level_gaps_hold(bin, b, 16.0f), "a 100,000 node binary tree keeps its gaps");

    // Mixed shapes: parents near the end of the array give long thin branches.
    const Tree rnd = random_tree(kN, 99, 40);
    const TreeLayoutResult r = rnd.run();
    expect(r.ok() && level_gaps_hold(rnd, r, 16.0f), "a 100,000 node random tree keeps its gaps");
    const TreeLayoutResult again = rnd.run();
    bool det = true;
    for (std::size_t i = 0; i < kN && det; ++i) {
        det = r.rects[i].x == again.rects[i].x && r.rects[i].y == again.rects[i].y;
    }
    expect(det, "the layout is deterministic");
}

} // namespace

int main() {
    exact_small();
    drawing_rules();
    mirror_symmetry();
    identical_subtrees();
    directions();
    collapsed_subtrees();
    statuses();
    large_trees();
    if (g_failures == 0) {
        std::puts("chart_tree_layout_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}
