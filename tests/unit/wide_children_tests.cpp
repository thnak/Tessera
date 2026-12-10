// SPDX-License-Identifier: MIT

// The wide-parent side table (include/tessera/ui/scene/wide_children.hpp): a parent with at least
// kWideChildren children lists the children that can carry a dirty subtree, and the dirty collect,
// the dirty clear and the summary refresh read that list instead of every child. The contract is
// that nothing observable changes, so each step of a random mutation sequence is checked against a
// brute-force walk of the whole tree.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/dirty_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using tessera::ui::Dirty;
using tessera::ui::DirtyPass;
using tessera::ui::has_any;
using tessera::ui::kWideChildren;
using tessera::ui::Node;
using tessera::ui::WideChildren;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "wide_children: " << message << "\n";
    }
    return condition;
}

// The summary a node must carry: its own flags and every descendant's, read from the flags alone.
Dirty truth(const Node& node) {
    Dirty total = node.dirty();
    for (const auto& child : node.children()) {
        total |= truth(*child);
    }
    return total;
}

bool summaries_hold(const Node& node) {
    if (node.subtree_dirty() != truth(node)) {
        return false;
    }
    for (const auto& child : node.children()) {
        if (!summaries_hold(*child)) {
            return false;
        }
    }
    return true;
}

void preorder(const Node& node, Dirty domain, std::vector<const Node*>& out) {
    if (has_any(node.dirty(), domain)) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        preorder(*child, domain, out);
    }
}

// The list is a sorted superset of the dirty children.
bool list_covers(const Node& parent) {
    WideChildren wide;
    const bool is_wide = parent.wide_children(wide);
    if (parent.children().size() < kWideChildren) {
        return !is_wide;
    }
    if (!is_wide || !std::is_sorted(wide.dirty.begin(), wide.dirty.end()) ||
        std::adjacent_find(wide.dirty.begin(), wide.dirty.end()) != wide.dirty.end()) {
        return false;
    }
    for (std::size_t index = 0; index < parent.children().size(); ++index) {
        if (parent.children()[index]->subtree_dirty() != Dirty::Clean &&
            !std::binary_search(wide.dirty.begin(), wide.dirty.end(),
                                static_cast<std::uint32_t>(index))) {
            return false;
        }
    }
    return true;
}

bool collect_matches(Node& root, Dirty domain) {
    DirtyPass pass(100000);
    pass.collect(root, domain);
    std::vector<const Node*> expected;
    preorder(root, domain, expected);
    if (pass.nodes().size() != expected.size()) {
        return false;
    }
    for (std::size_t index = 0; index < expected.size(); ++index) {
        if (pass.nodes()[index].node != expected[index]) {
            return false;
        }
    }
    return true;
}

struct Rng {
    std::uint32_t state = 12345;
    std::uint32_t next() {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    }
    std::size_t below(std::size_t bound) {
        return bound == 0 ? 0 : next() % bound;
    }
};

Dirty random_flags(Rng& rng) {
    constexpr Dirty kAll[] = {Dirty::Style, Dirty::Layout, Dirty::Paint, Dirty::Render};
    return kAll[rng.below(4)];
}

std::unique_ptr<Node> make_row(std::uint64_t id, Rng& rng) {
    auto row = std::make_unique<Node>(id);
    const std::size_t cells = rng.below(3);
    for (std::size_t cell = 0; cell < cells; ++cell) {
        row->add_child(std::make_unique<Node>(id * 100 + cell));
    }
    return row;
}

// Picks a random node under `root`.
Node* pick(Node& root, Rng& rng) {
    Node* cursor = &root;
    while (!cursor->children().empty() && rng.below(3) != 0) {
        cursor = cursor->children()[rng.below(cursor->children().size())].get();
    }
    return cursor;
}

bool fuzz() {
    Rng rng;
    Node root(1);
    std::uint64_t next_id = 10;
    // Start under the threshold so the table is created by the insert that crosses it.
    for (std::size_t index = 0; index < kWideChildren - 3; ++index) {
        root.add_child(make_row(next_id++, rng));
    }
    root.clear_subtree_dirty(Dirty::All);
    for (int step = 0; step < 4000; ++step) {
        switch (rng.below(9)) {
        case 0:
        case 1:
        case 2:
            pick(root, rng)->mark_dirty(random_flags(rng));
            break;
        case 3:
            pick(root, rng)->clear_dirty(random_flags(rng));
            break;
        case 4:
            pick(root, rng)->clear_subtree_dirty(random_flags(rng));
            break;
        case 5:
            root.add_child(make_row(next_id++, rng));
            break;
        case 6:
            root.insert_child(rng.below(root.children().size() + 1), make_row(next_id++, rng));
            break;
        case 7:
            if (!root.children().empty()) {
                const Node* victim = root.children()[rng.below(root.children().size())].get();
                (void)root.remove_child(*victim);
            }
            break;
        default:
            root.clear_subtree_dirty(Dirty::All);
            break;
        }
        if (!expect(summaries_hold(root), "every summary equals the flags beneath it") ||
            !expect(list_covers(root), "the dirty list covers every dirty child") ||
            !expect(collect_matches(root, Dirty::Paint | Dirty::Render | Dirty::Layout),
                    "the dirty collect equals a full walk")) {
            tessera::testing::err()
                << "  step " << step << ", children " << root.children().size() << "\n";
            return false;
        }
    }
    return true;
}

// Marks written below a parked parent are not listed (its children are not visited), so unpark
// rebuilds the list from the children.
bool parked_parent_rebuilds() {
    Rng rng;
    Node root(1);
    for (std::size_t index = 0; index < kWideChildren + 5; ++index) {
        root.add_child(make_row(100 + index, rng));
    }
    root.clear_subtree_dirty(Dirty::All);
    root.park();
    root.children()[7]->mark_dirty(Dirty::Paint);
    root.unpark();
    return expect(list_covers(root), "unpark rebuilds the list") &&
           expect(collect_matches(root, Dirty::Paint), "the collect after unpark equals a walk");
}

bool narrow_parent_has_no_table() {
    Node root(1);
    for (std::size_t index = 0; index < kWideChildren - 1; ++index) {
        root.add_child(std::make_unique<Node>(10 + index));
    }
    WideChildren wide;
    const bool narrow_before = !root.wide_children(wide);
    root.add_child(std::make_unique<Node>(999));
    const bool wide_after = root.wide_children(wide);
    const Node* last = root.children().back().get();
    (void)root.remove_child(*last);
    return expect(narrow_before, "a parent under the threshold has no table") &&
           expect(wide_after, "the child that reaches the threshold creates it") &&
           expect(!root.wide_children(wide), "dropping below the threshold removes it");
}

} // namespace

int main() {
    if (!narrow_parent_has_no_table()) {
        return 1;
    }
    if (!parked_parent_rebuilds()) {
        return 2;
    }
    if (!fuzz()) {
        return 3;
    }
    return 0;
}
