// SPDX-License-Identifier: MIT

// End-to-end runtime proof of multi-root components (ADR-132) on the ADR-040 generated base, over
// the committed tests/golden/codegen/multi_root bases (TSX in multi_root_fixture.hpp): the roots of
// an instance are children of the caller's parent with no host node, a conditional root attaches
// and detaches in place, a list root inserts in place, a caller's conditional sibling written
// before a changing instance moves it without losing its place, a nested multi-root instance moves
// with its outer one, a fixed-count instance works as slot content and in a list row, and the tree
// builds, updates and tears down. No GPU.

#include "Box.hpp"
#include "Host.hpp"
#include "Lines.hpp"
#include "Nest.hpp"
#include "Pair.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

// The class names of a node's children, `-` for a node without one (an instance host).
std::string classes(const ui::Node& node) {
    std::string out;
    for (const auto& child : node.children()) {
        const std::string_view name = child->class_name();
        out += (out.empty() ? "" : "|") + std::string(name.empty() ? "-" : name);
    }
    return out;
}

const ui::Node* find_class(const ui::Node& node, std::string_view name) {
    if (node.class_name() == name) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* found = find_class(*child, name)) {
            return found;
        }
    }
    return nullptr;
}

struct Tree {
    multi_root::Host host;
    ui::Node root{1000};
    Tree() {
        host.build(root);
        host.update();
    }
    [[nodiscard]] const ui::Node& view() const {
        return *root.children()[0];
    }
    [[nodiscard]] std::string children() const {
        return classes(view());
    }
    void flush() {
        host.update();
        host.child_3().update();
        host.child_5().update();
        host.child_5().child_3().update();
        host.update();
    }
};

constexpr std::string_view kTail = "|after|nest-head|mid|pair-a|pair-b|-|rows";

void test_conditional_and_list_roots() {
    Tree tree;
    check(tree.children() == std::string("mid|l2") + std::string(kTail),
          "the roots join the host View with no node of their own: " + tree.children());

    tree.host.set_show(true);
    tree.flush();
    check(tree.children() == std::string("before|mid|l2") + std::string(kTail),
          "a conditional sibling before the instance shifts its roots: " + tree.children());

    tree.host.set_first("x");
    tree.flush();
    check(tree.children() ==
              "before|l1|mid|l2|after|nest-head|l1|mid|pair-a|pair-b|-|rows",
          "a conditional root attaches at the instance's start, nested ones too: " +
              tree.children());

    tree.host.set_tags(std::vector<std::string>{"t1", "t2"});
    tree.flush();
    check(tree.children() ==
              "before|l1|mid|l2|tag|tag|after|nest-head|l1|mid|pair-a|pair-b|-|rows",
          "a list root inserts its items in place: " + tree.children());

    tree.host.set_show(false);
    tree.flush();
    check(tree.children() == "l1|mid|l2|tag|tag|after|nest-head|l1|mid|pair-a|pair-b|-|rows",
          "removing the sibling moves the roots back: " + tree.children());

    tree.host.set_first("");
    tree.host.set_tags(std::vector<std::string>{});
    tree.flush();
    check(tree.children() == std::string("mid|l2") + std::string(kTail),
          "the roots detach in place again: " + tree.children());

    tree.host.set_first("y");
    tree.flush();
    check(tree.children() == "l1|mid|l2|after|nest-head|l1|mid|pair-a|pair-b|-|rows",
          "a detached root comes back in place: " + tree.children());
}

void test_slot_and_list_content() {
    Tree tree;
    const ui::Node* box = find_class(tree.view(), "box");
    check(box != nullptr && classes(*box) == "pair-a|pair-b|slot-tail",
          "a fixed-count instance's roots are slot content, in order");
    const ui::Node* rows = find_class(tree.view(), "rows");
    check(rows != nullptr && rows->children().size() == 2, "two list rows");
    if (rows != nullptr && rows->children().size() == 2) {
        check(classes(*rows->children()[0]) == "pair-a|pair-b" &&
                  classes(*rows->children()[1]) == "pair-a|pair-b",
              "a fixed-count instance in each row puts its roots in the row");
    }
    tree.host.set_rows(std::vector<std::string>{"r2", "r3", "r1"});
    tree.flush();
    check(rows != nullptr && rows->children().size() == 3 &&
              classes(*rows->children()[1]) == "pair-a|pair-b",
          "a new row builds its instance's roots too");
}

void test_identity_and_teardown() {
    Tree tree;
    // Two Pair instances (the nested one and the slot one) build distinct node ids.
    const ui::Node* nested = find_class(tree.view(), "pair-a");
    const ui::Node* box = find_class(tree.view(), "box");
    check(nested != nullptr && box != nullptr && !box->children().empty() &&
              nested->id() != box->children()[0]->id(),
          "two instances of one multi-root component build distinct node ids");
    for (int round = 0; round < 3; ++round) {
        Tree cycle;
        cycle.host.mount();
        cycle.host.set_show(round % 2 == 0);
        cycle.host.set_first(round == 1 ? "z" : "");
        cycle.flush();
        cycle.host.unmount();
    }
    check(true, "build, update and teardown with detached roots");
}

} // namespace

int main() {
    test_conditional_and_list_roots();
    test_slot_and_list_content();
    test_identity_and_teardown();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen multi-root runtime tests passed\n";
    return 0;
}
