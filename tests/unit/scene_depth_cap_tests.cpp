// SPDX-License-Identifier: MIT
//
// The scene-depth insertion invariant (kMaxSceneDepth, docs/design/scene-graph.md section 5):
// add_child/insert_child refuse an insertion that would cross the cap, so every recursive
// whole-scene walk (paint, dirty, layout, hit test, focus) is bounded by construction rather than
// by per-walk budgets. The chain is built top-down through the public API exactly the way
// generated code builds it, at cap+50 so the attempt itself is cheap; the refusal must leave the
// parent untouched and must also refuse reparenting a built subtree under a deep node (the
// child's cached height is part of the check). Removing the deepest branch must lower the cached
// heights so the cap is reachable again afterwards.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <utility>

namespace {

using tessera::ui::Node;

bool check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scene_depth_cap: " << message << "\n";
    }
    return condition;
}

// Builds a linear chain of `depth` nodes (root at depth 0) top-down and returns the deepest node.
Node* make_chain(Node& root, std::size_t depth, std::uint64_t id_base) {
    Node* cursor = &root;
    for (std::size_t level = 0; level < depth; ++level) {
        cursor = &cursor->add_child(std::make_unique<Node>(id_base + level));
    }
    return cursor;
}

bool refused_a_leaf(Node& parent) {
    try {
        parent.add_child(std::make_unique<Node>(999'999));
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

std::uint32_t height_of(const Node& node) {
    return node.subtree_height();
}

bool normal_scene_unaffected() {
    // A wide, shallow scene - the shape virtual lists and generated components actually build -
    // attaches and detaches freely, and the cached height tracks the deepest branch.
    std::unique_ptr<Node> root = std::make_unique<Node>(1);
    Node* first = &root->add_child(std::make_unique<Node>(2));
    (void)first->add_child(std::make_unique<Node>(3));
    if (!check(height_of(*root) == 2, "height of a shallow chain is exact")) {
        return false;
    }
    std::unique_ptr<Node> branch;
    for (std::size_t i = 0; i < 40; ++i) {
        branch = std::make_unique<Node>(100 + i);
        root->add_child(std::move(branch));
    }
    if (!check(root->children().size() == 41 && height_of(*root) == 2,
               "shallow siblings do not raise the height")) {
        return false;
    }
    return true;
}

bool chain_refused_at_cap() {
    std::unique_ptr<Node> root = std::make_unique<Node>(1);
    Node* cursor = &*root;
    // Build to a root-to-leaf path of kMaxDepth-1 nodes (root height kMaxDepth-2): the next
    // insert is still accepted, the one after is not.
    for (std::size_t level = 0; level + 2 < Node::kMaxDepth; ++level) {
        cursor = &cursor->add_child(std::make_unique<Node>(10 + level));
    }
    if (!check(height_of(*root) == Node::kMaxDepth - 2, "height two below the cap after build")) {
        return false;
    }
    cursor = &cursor->add_child(std::make_unique<Node>(10'000));
    if (!check(height_of(*root) == Node::kMaxDepth - 1, "height reaches one below the cap")) {
        return false;
    }
    const std::size_t children_before = cursor->children().size();
    if (!check(refused_a_leaf(*cursor), "inserting past the cap is refused")) {
        return false;
    }
    if (!check(cursor->children().size() == children_before,
               "a refused insertion leaves the parent untouched")) {
        return false;
    }
    // insert_child refuses the same way, at an explicit index.
    bool refused_insert = false;
    try {
        cursor->insert_child(0, std::make_unique<Node>(999'998));
    } catch (const std::invalid_argument&) {
        refused_insert = true;
    }
    if (!check(refused_insert, "insert_child past the cap is refused")) {
        return false;
    }
    return true;
}

bool reparent_under_deep_refused() {
    // A subtree that is legal on its own (height 60) must still be refused under a node that is
    // already 460 deep: 460 + 1 + 60 > 512. The check uses the child's cached height, so the
    // refusal costs no walk of the subtree itself.
    std::unique_ptr<Node> root = std::make_unique<Node>(1);
    Node* deep = make_chain(*root, 460, 20'000);
    std::unique_ptr<Node> subtree = std::make_unique<Node>(30'000);
    (void)make_chain(*subtree, 60, 31'000);
    if (!check(height_of(*subtree) == 60, "built subtree height is exact")) {
        return false;
    }
    bool refused = false;
    try {
        deep->add_child(std::move(subtree));
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    if (!check(refused, "reparenting a tall subtree under a deep node is refused")) {
        return false;
    }
    // The same subtree under a shallow node attaches fine (the refused copy above was destroyed
    // with the exception, so rebuild it).
    std::unique_ptr<Node> shallow_root = std::make_unique<Node>(40'000);
    std::unique_ptr<Node> rebuilt = std::make_unique<Node>(30'000);
    (void)make_chain(*rebuilt, 60, 31'000);
    shallow_root->add_child(std::move(rebuilt));
    return check(height_of(*shallow_root) == 61, "the tall subtree attaches under a shallow node");
}

bool removal_lowers_height() {
    std::unique_ptr<Node> root = std::make_unique<Node>(1);
    Node* mid = make_chain(*root, 10, 50'000);
    Node* leaf = make_chain(*mid, 30, 51'000);
    if (!check(height_of(*root) == 40, "height before removal")) {
        return false;
    }
    // The branch directly under `mid`: the first node of the 30-deep chain.
    Node& branch = *mid->children().front();
    std::unique_ptr<Node> removed = mid->remove_child(branch);
    (void)removed;
    (void)leaf;
    // `mid` is now a leaf at scene depth 10, so the root's height drops to 10.
    if (!check(height_of(*root) == 10, "removing the deepest branch lowers the height")) {
        return false;
    }
    return true;
}

// Removal stops scanning at a sibling as tall as the child that left; the height must still drop
// once the last of them goes.
bool removal_with_equal_siblings_lowers_height() {
    std::unique_ptr<Node> root = std::make_unique<Node>(1);
    Node& list = root->add_child(std::make_unique<Node>(2));
    for (int i = 0; i < 3; ++i) {
        Node& row = list.add_child(std::make_unique<Node>(10 + i));
        static_cast<void>(row.add_child(std::make_unique<Node>(20 + i)));
    }
    static_cast<void>(list.add_child(std::make_unique<Node>(30))); // a shorter sibling
    for (int i = 0; i < 3; ++i) {
        if (!check(height_of(*root) == 3, "a remaining tall row keeps the height")) {
            return false;
        }
        static_cast<void>(list.remove_child(*list.children().front()));
    }
    return check(height_of(*root) == 2, "the last tall row lowers the height");
}

} // namespace

int main() {
    if (!removal_with_equal_siblings_lowers_height()) {
        return 5;
    }
    if (!normal_scene_unaffected()) {
        return 1;
    }
    if (!chain_refused_at_cap()) {
        return 2;
    }
    if (!reparent_under_deep_refused()) {
        return 3;
    }
    if (!removal_lowers_height()) {
        return 4;
    }
    tessera::testing::out() << "scene_depth_cap: ok\n";
    return 0;
}
