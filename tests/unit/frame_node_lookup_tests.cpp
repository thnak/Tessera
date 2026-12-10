// SPDX-License-Identifier: MIT
//
// `frame::detail::NodeLookup` and its retained snapshots: a steady frame resolves the ids it asks
// for without walking the scene, and any change to the scene's shape - a child added, inserted or
// removed, an id reassigned, a subtree destroyed - makes the next lookup walk again, so a cached
// node is never returned for an id it no longer has. Deterministic: hand-built scenes only.

#include "node_lookup.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <memory>
#include <vector>

namespace {

using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::frame::detail::NodeLookup;
using tessera::ui::frame::detail::NodeLookupBuffer;
using tessera::ui::frame::detail::resolve_ids;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_node_lookup: " << message << "\n";
    }
    return condition;
}

// Resolves `ids` against `root` and returns the node for `query`.
Node* look(NodeLookupBuffer& buffer, Node& root, const std::vector<NodeId>& ids, NodeId query) {
    NodeLookup lookup(buffer);
    resolve_ids(root, lookup, ids, [](NodeId id) { return id; });
    return lookup.find(query);
}

// root(1) -> a(2) -> a1(4); root -> b(3)
struct Scene {
    Node root{1};
    Node* a = nullptr;
    Node* a1 = nullptr;
    Node* b = nullptr;
    Scene() {
        a = &root.add_child(std::make_unique<Node>(2));
        a1 = &a->add_child(std::make_unique<Node>(4));
        b = &root.add_child(std::make_unique<Node>(3));
    }
};

bool test_a_steady_lookup_walks_once() {
    Scene scene;
    NodeLookupBuffer buffer;
    bool ok = expect(look(buffer, scene.root, {4, 3}, 4) == scene.a1, "resolves a nested id");
    ok =
        expect(look(buffer, scene.root, {3, 4}, 3) == scene.b, "the same ids in any order reuse") &&
        ok;
    ok = expect(buffer.walks == 1 && buffer.reuses == 1, "one walk, one reuse") && ok;
    ok = expect(look(buffer, scene.root, {4, 99}, 99) == nullptr, "an absent id stays null") && ok;
    ok = expect(look(buffer, scene.root, {4, 99}, 4) == scene.a1 && buffer.reuses == 2,
                "an absent id is cached too") &&
         ok;
    return ok;
}

bool test_different_id_sets_keep_their_own_snapshots() {
    Scene scene;
    NodeLookupBuffer buffer;
    (void)look(buffer, scene.root, {2}, 2);
    (void)look(buffer, scene.root, {3}, 3);
    (void)look(buffer, scene.root, {4}, 4);
    const std::uint64_t walks = buffer.walks;
    bool ok = expect(look(buffer, scene.root, {2}, 2) == scene.a, "first set") &&
              expect(look(buffer, scene.root, {3}, 3) == scene.b, "second set") &&
              expect(look(buffer, scene.root, {4}, 4) == scene.a1, "third set");
    return expect(buffer.walks == walks, "alternating sets do not walk") && ok;
}

bool test_another_root_does_not_reuse() {
    Scene one;
    Scene two;
    NodeLookupBuffer buffer;
    bool ok = expect(look(buffer, one.root, {3}, 3) == one.b, "first scene");
    ok = expect(look(buffer, two.root, {3}, 3) == two.b, "a second scene resolves its own node") &&
         ok;
    return ok;
}

bool test_structure_changes_walk_again() {
    Scene scene;
    NodeLookupBuffer buffer;
    (void)look(buffer, scene.root, {5, 4}, 4);
    bool ok = expect(look(buffer, scene.root, {5, 4}, 5) == nullptr, "5 is not there yet");

    Node& added = scene.b->add_child(std::make_unique<Node>(5));
    ok = expect(look(buffer, scene.root, {5, 4}, 5) == &added, "an added child is found") && ok;

    Node& inserted = scene.root.insert_child(0, std::make_unique<Node>(6));
    ok = expect(look(buffer, scene.root, {6, 5}, 6) == &inserted, "an inserted child is found") &&
         ok;

    std::unique_ptr<Node> removed = scene.b->remove_child(added);
    ok = expect(look(buffer, scene.root, {5, 4}, 5) == nullptr, "a removed child is gone") && ok;
    return ok;
}

bool test_an_id_reassigned_is_not_served_stale() {
    Scene scene;
    NodeLookupBuffer buffer;
    bool ok = expect(look(buffer, scene.root, {3}, 3) == scene.b, "found before");
    scene.b->set_id(30);
    ok = expect(look(buffer, scene.root, {3}, 3) == nullptr, "the old id no longer resolves") && ok;
    ok = expect(look(buffer, scene.root, {30}, 30) == scene.b, "the new id does") && ok;
    return ok;
}

bool test_the_last_duplicate_in_pre_order_wins() {
    Scene scene;
    Node& dup = scene.b->add_child(std::make_unique<Node>(4)); // the same id as a1, later in order
    NodeLookupBuffer buffer;
    bool ok = expect(look(buffer, scene.root, {4}, 4) == &dup, "the walk keeps the last duplicate");
    ok = expect(look(buffer, scene.root, {4}, 4) == &dup && buffer.reuses == 1,
                "and so does the reused snapshot") &&
         ok;
    return ok;
}

bool test_a_destroyed_scene_never_serves_its_nodes() {
    NodeLookupBuffer buffer;
    {
        Scene gone;
        (void)look(buffer, gone.root, {3}, 3);
    }
    Scene next;
    return expect(look(buffer, next.root, {3}, 3) == next.b,
                  "a new scene resolves its own node after the old one was destroyed");
}

// A hover: the nodes in transition change every frame, so no two lookups ask for the same ids. The
// first walks, the second (same scene, new ids) builds the index, and every later one is a search.
bool test_changing_id_sets_stop_walking_once_the_scene_is_steady() {
    Scene scene;
    NodeLookupBuffer buffer;
    (void)look(buffer, scene.root, {2}, 2);
    (void)look(buffer, scene.root, {3}, 3);
    const std::uint64_t walks = buffer.walks;
    bool ok = expect(walks == 2, "one targeted walk, then one walk that builds the index");
    ok = expect(look(buffer, scene.root, {4, 3}, 4) == scene.a1, "a new id set resolves") && ok;
    ok = expect(look(buffer, scene.root, {1, 2, 99}, 2) == scene.a, "and another") && ok;
    ok = expect(look(buffer, scene.root, {1, 2, 99}, 99) == nullptr, "an absent id stays null") &&
         ok;
    ok = expect(buffer.walks == walks && buffer.indexed >= 2,
                "no further walk, the index answered") &&
         ok;
    return ok;
}

bool test_the_index_keeps_the_last_duplicate_in_pre_order() {
    Scene scene;
    Node& dup = scene.b->add_child(std::make_unique<Node>(4)); // the same id as a1, later in order
    NodeLookupBuffer buffer;
    (void)look(buffer, scene.root, {2}, 2);
    (void)look(buffer, scene.root, {3}, 3); // builds the index
    bool ok =
        expect(look(buffer, scene.root, {4, 1}, 4) == &dup, "the index keeps the last duplicate");
    return expect(buffer.indexed >= 1, "answered from the index") && ok;
}

bool test_the_index_is_dropped_when_the_scene_changes() {
    Scene scene;
    NodeLookupBuffer buffer;
    (void)look(buffer, scene.root, {2}, 2);
    (void)look(buffer, scene.root, {3}, 3); // builds the index
    bool ok = expect(look(buffer, scene.root, {4, 1}, 4) == scene.a1, "indexed before");
    scene.a1->set_id(40);
    ok = expect(look(buffer, scene.root, {4, 1}, 4) == nullptr,
                "a reassigned id is not served stale") &&
         ok;
    Node& added = scene.b->add_child(std::make_unique<Node>(7));
    ok = expect(look(buffer, scene.root, {7, 1}, 7) == &added, "an added child is found") && ok;
    ok = expect(look(buffer, scene.root, {40, 1}, 40) == scene.a1, "the new id resolves") && ok;
    return ok;
}

bool test_an_index_never_serves_another_root() {
    Scene one;
    Scene two;
    NodeLookupBuffer buffer;
    (void)look(buffer, one.root, {2}, 2);
    (void)look(buffer, one.root, {3}, 3); // indexes the first scene
    return expect(look(buffer, two.root, {4, 1}, 4) == two.a1,
                  "a second scene resolves its own node");
}

bool test_an_id_of_zero_walks_and_still_resolves() {
    Scene scene;
    Node& anonymous = scene.b->add_child(std::make_unique<Node>(0));
    NodeLookupBuffer buffer;
    (void)look(buffer, scene.root, {2}, 2);
    (void)look(buffer, scene.root, {3}, 3); // builds an index with no id-0 nodes
    return expect(look(buffer, scene.root, {0, 1}, 0) == &anonymous, "id 0 resolves by walking");
}

} // namespace

int main() {
    bool ok = true;
    ok = test_a_steady_lookup_walks_once() && ok;
    ok = test_different_id_sets_keep_their_own_snapshots() && ok;
    ok = test_another_root_does_not_reuse() && ok;
    ok = test_structure_changes_walk_again() && ok;
    ok = test_an_id_reassigned_is_not_served_stale() && ok;
    ok = test_the_last_duplicate_in_pre_order_wins() && ok;
    ok = test_a_destroyed_scene_never_serves_its_nodes() && ok;
    ok = test_changing_id_sets_stop_walking_once_the_scene_is_steady() && ok;
    ok = test_the_index_keeps_the_last_duplicate_in_pre_order() && ok;
    ok = test_the_index_is_dropped_when_the_scene_changes() && ok;
    ok = test_an_index_never_serves_another_root() && ok;
    ok = test_an_id_of_zero_walks_and_still_resolves() && ok;
    if (!ok) {
        tessera::testing::err() << "frame_node_lookup: failed\n";
        return 1;
    }
    tessera::testing::out() << "frame_node_lookup: ok\n";
    return 0;
}
