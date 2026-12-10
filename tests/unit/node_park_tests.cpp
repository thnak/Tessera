// SPDX-License-Identifier: MIT
//
// Parked children (ADR-087 slice 1): a parked node shows no children to the passes, a write below
// it marks nothing above it, parking and unparking are journalled as removals and insertions, and
// the whole subtree is dirty again after unparking.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"

#include <memory>

namespace {

using namespace tessera::ui;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "node_park: " << message << "\n";
    }
    return condition;
}

struct Tree {
    Node root{1};
    Node* row = nullptr;
    Node* cell = nullptr;
    Node* leaf = nullptr;
    Tree() {
        row = &root.add_child(std::make_unique<Node>(2));
        cell = &row->add_child(std::make_unique<Node>(3));
        leaf = &cell->add_child(std::make_unique<Node>(4));
        root.clear_subtree_dirty(Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render |
                                 Dirty::Children);
    }
};

bool parked_hides_children() {
    Tree t;
    const std::uint64_t before = scene_structure_epoch();
    t.row->park();
    return expect(t.row->parked(), "the node reports it is parked") &&
           expect(t.row->live_children().empty(), "the passes see no children") &&
           expect(t.row->children().size() == 1, "the node still owns its child") &&
           expect(scene_structure_epoch() > before, "parking is a structure change") &&
           expect(t.root.live_children().size() == 1, "the parent still sees the parked node") &&
           expect(t.cell->parent() == t.row, "the parked child keeps its parent");
}

bool write_below_marks_nothing_above() {
    Tree t;
    t.row->park();
    t.root.clear_subtree_dirty(Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render |
                               Dirty::Children);
    t.leaf->mark_dirty(Dirty::Style | Dirty::Paint);
    return expect(has_any(t.leaf->dirty(), Dirty::Style), "the node itself is dirty") &&
           expect(!has_any(t.row->subtree_dirty(), Dirty::Style),
                  "the parked node's summary stays clean") &&
           expect(!has_any(t.root.subtree_dirty(), Dirty::Style),
                  "nothing above the parked node is marked");
}

bool unpark_restores_and_marks() {
    Tree t;
    t.row->park();
    t.root.clear_subtree_dirty(Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render |
                               Dirty::Children);
    const std::uint64_t before = scene_structure_epoch();
    t.row->unpark();
    return expect(!t.row->parked(), "unparked") &&
           expect(t.row->live_children().size() == 1, "the passes see the child again") &&
           expect(scene_structure_epoch() > before, "unparking is a structure change") &&
           expect(has_any(t.leaf->dirty(), Dirty::Style | Dirty::Layout),
                  "a descendant is dirty: the caches forgot it") &&
           expect(has_any(t.root.subtree_dirty(), Dirty::Layout),
                  "the ancestors know a subtree needs layout");
}

bool mutation_while_parked_is_owned() {
    Tree t;
    t.row->park();
    t.row->add_child(std::make_unique<Node>(5));
    const bool owned = t.row->children().size() == 2;
    const bool still_hidden = t.row->live_children().empty();
    t.row->unpark();
    return expect(owned, "a child added while parked is owned") &&
           expect(still_hidden, "and stays hidden") &&
           expect(t.row->live_children().size() == 2, "and shows after unparking");
}

bool childless_node_does_not_park() {
    Node lonely{9};
    lonely.park();
    return expect(!lonely.parked(), "a node without children has nothing to park");
}

} // namespace

int main() {
    bool ok = true;
    ok = parked_hides_children() && ok;
    ok = write_below_marks_nothing_above() && ok;
    ok = unpark_restores_and_marks() && ok;
    ok = mutation_while_parked_is_owned() && ok;
    ok = childless_node_does_not_park() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "node_park: ok\n";
    return 0;
}
