// SPDX-License-Identifier: MIT

// End-to-end runtime proof of named and indexed slots and slot forwarding (ADR-131) on the ADR-040
// generated base, over the committed tests/golden/codegen/slots bases (TSX in slots_fixture.hpp):
// a named slot's wrapper draws only while the caller passes content, conditional and ternary named
// content attaches in place inside the callee, an indexed slot shows one entry and keeps the others
// alive, forwarded children land in the inner component's slot past its static node, and the whole
// tree builds, updates and tears down. No GPU.

#include "Page.hpp"
#include "Shell.hpp"
#include "Switcher.hpp"
#include "Wrap.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

// Every painted text under `node`, pre-order: `body|main`.
void collect(const ui::Node& node, std::string& out) {
    const auto& paint = node.paint_data();
    if (paint.has_value() && !paint->text.empty()) {
        out += (out.empty() ? "" : "|") + paint->text;
    }
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

std::string texts(const ui::Node& node) {
    std::string out;
    collect(node, out);
    return out;
}

// The class names of a callee root's children: `shell-body|shell-footer`.
std::string regions(const ui::Node& host) {
    std::string out;
    if (host.children().empty()) {
        return out;
    }
    for (const auto& child : host.children()[0]->children()) {
        out += (out.empty() ? "" : "|") + std::string(child->class_name());
    }
    return out;
}

struct Tree {
    slots::Page page;
    ui::Node root{1000};
    Tree() {
        page.build(root);
        page.update();
    }
    [[nodiscard]] const ui::Node& host(std::size_t index) const {
        return *root.children()[0]->children()[index];
    }
    void flush() {
        page.update();
        page.child_2().update();
        page.child_7().update();
        page.child_11().update();
        page.update();
    }
};

void test_named_slots() {
    Tree tree;
    const ui::Node& shell = tree.host(0);
    check(regions(shell) == "shell-body|shell-footer",
          "an absent named slot draws no region: " + regions(shell));
    check(texts(shell) == "body|main",
          "the footer shows the ternary's else branch: " + texts(shell));

    tree.page.set_showHeader(true);
    tree.flush();
    check(regions(shell) == "shell-header|shell-body|shell-footer",
          "passing header content draws the header region: " + regions(shell));
    check(texts(shell) == "one|body|main",
          "the conditional header content attaches inside the region: " + texts(shell));

    tree.page.set_label("two");
    tree.flush();
    check(texts(shell) == "two|body|main", "caller-owned slot content follows caller state");

    tree.page.set_alt(true);
    tree.flush();
    check(texts(shell) == "two|body|alt", "the ternary footer swaps in place: " + texts(shell));

    tree.page.set_showHeader(false);
    tree.flush();
    check(regions(shell) == "shell-body|shell-footer", "removing the content hides the region");
    tree.page.set_showHeader(true);
    tree.flush();
    check(texts(shell) == "two|body|alt", "showing it again reattaches the same content");
}

void test_indexed_slot() {
    Tree tree;
    const ui::Node& switcher = tree.host(1);
    check(texts(switcher) == "head|p0|tail", "entry 0 shows between the static texts");
    const ui::Node* first = switcher.children()[0]->children()[1].get();

    tree.page.set_tab(1);
    tree.flush();
    check(texts(switcher) == "head|one|tail",
          "entry 1 replaces entry 0 in place: " + texts(switcher));
    tree.page.set_label("two");
    tree.flush();
    check(texts(switcher) == "head|two|tail", "the shown entry follows caller state");

    tree.page.set_tab(7);
    tree.flush();
    check(texts(switcher) == "head|tail", "an index outside the list shows nothing");
    tree.page.set_tab(-1);
    tree.flush();
    check(texts(switcher) == "head|tail", "a negative index shows nothing");

    tree.page.set_tab(0);
    tree.flush();
    check(texts(switcher) == "head|p0|tail", "entry 0 comes back");
    check(switcher.children()[0]->children()[1].get() == first,
          "the hidden entry was kept alive, not rebuilt");
}

void test_forwarding() {
    Tree tree;
    const ui::Node& wrap = tree.host(2);
    check(texts(wrap) == "wrapped|lead|inner",
          "forwarded header and children land in Shell's slots: " + texts(wrap));

    tree.page.set_alt(true);
    tree.flush();
    check(texts(wrap) == "wrapped|lead|inner|extra",
          "conditional content inside a forward attaches past the static node: " + texts(wrap));
    tree.page.set_alt(false);
    tree.flush();
    check(texts(wrap) == "wrapped|lead|inner", "and detaches again: " + texts(wrap));
}

void test_teardown() {
    for (int round = 0; round < 3; ++round) {
        Tree tree;
        tree.page.mount();
        tree.page.set_showHeader(round % 2 == 0);
        tree.page.set_tab(round);
        tree.flush();
        tree.page.unmount();
    }
    check(true, "build, update and teardown with hidden entries and detached content");
}

} // namespace

int main() {
    test_named_slots();
    test_indexed_slot();
    test_forwarding();
    test_teardown();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen slots runtime tests passed\n";
    return 0;
}
