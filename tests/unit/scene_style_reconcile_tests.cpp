// SPDX-License-Identifier: MIT
//
// SceneStyleTree::reconcile: a child-list change brings the captured tree up to date without
// capturing the scene again, and the result equals a tree captured from scratch. Also pins that the
// captured views carry their children, which sibling selectors (`+`, :first-child) read.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <memory>
#include <string>
#include <vector>

namespace {

using tessera::ui::Dirty;
using tessera::ui::Node;
using tessera::ui::style::SceneStyleTree;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::unique_ptr<Node> make(std::uint64_t id, const char* classes) {
    auto node = std::make_unique<Node>(id);
    node->set_element_kind("div");
    node->set_class_name(classes);
    return node;
}

std::string value(tessera::ui::style::ComputedStyle& style, const char* name) {
    const auto found = style.find(name);
    return found != nullptr ? std::string(*found) : std::string("-");
}

void collect(Node& node, std::vector<Node*>& out) {
    out.push_back(&node);
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

// Every node's style in `tree` equals the one a fresh capture gives.
void check_same_as_fresh(const tessera::ui::style::CompiledStyleSheet& sheet, SceneStyleTree& tree,
                         Node& root, const char* what) {
    SceneStyleTree fresh(root);
    fresh.begin_memo();
    std::vector<Node*> nodes;
    collect(root, nodes);
    for (Node* node : nodes) {
        const auto& got = tree.resolve(sheet, *node);
        const auto& want = fresh.resolve(sheet, *node);
        for (const char* property : {"height", "margin-top", "width", "color"}) {
            auto a = got;
            auto b = want;
            check(value(a, property) == value(b, property),
                  std::string(what) + ": node " + std::to_string(node->id()) + " " + property +
                      " is " + value(a, property) + ", fresh " + value(b, property));
        }
    }
}

} // namespace

int main() {
    // Sibling selectors read the parent's child list, so the captured views must carry it.
    {
        Node root(1);
        root.set_element_kind("div");
        Node* first = &root.add_child(make(2, "r"));
        Node* second = &root.add_child(make(3, "r"));
        const auto sheet = tessera::ui::style::compile_stylesheet(
            ".r{height:10px}.r:first-child{height:14px}.r+.r{margin-top:3px}");
        SceneStyleTree tree(root);
        tree.begin_memo();
        auto a = tree.compute(sheet, *first);
        auto b = tree.compute(sheet, *second);
        check(value(a, "height") == "14px", ":first-child applies to the first child");
        check(value(b, "height") == "10px", ":first-child skips the second child");
        check(value(b, "margin-top") == "3px", "the adjacent sibling rule applies");
        check(value(a, "margin-top") != "3px", "the adjacent sibling rule skips the first child");
    }

    const auto sheet = tessera::ui::style::compile_stylesheet(
        ".box{width:100px}.r{height:10px;color:#111}.box .r{margin-top:1px}.w{width:80px}"
        ".box > .box .r{color:#222}");
    Node root(1);
    root.set_element_kind("div");
    root.set_class_name("box");
    Node* inner = &root.add_child(make(2, "box"));
    Node* leaf_a = &inner->add_child(make(3, "r"));
    Node* leaf_b = &inner->add_child(make(4, "r w"));
    Node* other = &root.add_child(make(5, "r"));
    (void)leaf_b;

    SceneStyleTree tree(root);
    tree.begin_memo();
    check_same_as_fresh(sheet, tree, root, "initial");
    const auto* kept = &tree.resolve(sheet, *leaf_a);
    (void)tree.take_resolved();

    // Insert: only the new subtree is computed; existing slots keep their style and address.
    tree.begin_memo(true);
    Node* added = &inner->insert_child(1, make(6, "r w"));
    added->add_child(make(7, "r"));
    check(tree.reconcile(root), "reconcile accepts an insert");
    check_same_as_fresh(sheet, tree, root, "after insert");
    check(&tree.resolve(sheet, *leaf_a) == kept, "an untouched node keeps its memo slot");
    check(tree.take_resolved() == 2, "only the two new nodes were computed");
    root.clear_subtree_dirty(Dirty::All);

    // Remove: the node's subtree leaves; the rest stays.
    {
        auto taken = inner->remove_child(*added);
        check(tree.reconcile(root), "reconcile accepts a remove");
        check_same_as_fresh(sheet, tree, root, "after remove");
        check(tree.take_resolved() == 0, "a remove computes nothing");
    }
    root.clear_subtree_dirty(Dirty::All);

    // Move between parents, in both orders the two reconciles may meet it.
    {
        auto moved = inner->remove_child(*leaf_a);
        root.add_child(std::move(moved));
        check(tree.reconcile(root), "reconcile accepts a move");
        check_same_as_fresh(sheet, tree, root, "after move");
    }
    root.clear_subtree_dirty(Dirty::All);

    // Replace: a different node can take a freed node's address; the serial tells them apart.
    for (int round = 0; round < 8; ++round) {
        auto gone = root.remove_child(*other);
        gone.reset();
        other = &root.add_child(make(100 + round, "r w"));
        check(tree.reconcile(root), "reconcile accepts a replace");
        check_same_as_fresh(sheet, tree, root, "after replace");
        root.clear_subtree_dirty(Dirty::All);
    }

    // Churn: a list that hides and shows rows every frame retires and appends subtrees without end.
    // Retired slots are reused, so the tables stay bounded and the tree never asks for a rebuild
    // (before, every retired slot stayed dead until `needs_rebuild` forced a full capture).
    {
        for (int round = 0; round < 3000; ++round) {
            auto gone = root.remove_child(*other);
            gone.reset();
            other = &root.add_child(make(1000 + round, "r w"));
            other->add_child(make(5000 + round, "r"));
            other->add_child(make(9000 + round, "r"));
            check(tree.reconcile(root), "reconcile accepts churn");
            check(!tree.needs_rebuild(), "churn does not grow the dead slots");
            root.clear_subtree_dirty(Dirty::All);
            if (round % 500 == 0 || round == 2999) {
                check_same_as_fresh(sheet, tree, root, "after churn");
            }
        }
    }

    // A node the tree never captured cannot be reconciled: the caller rebuilds.
    {
        Node stranger(900);
        Node* lone = &stranger.add_child(make(901, "r"));
        (void)lone;
        check(!tree.reconcile(stranger), "reconcile declines a scene it did not capture");
    }
    return failures == 0 ? 0 : 1;
}
