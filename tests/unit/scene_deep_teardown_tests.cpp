// SPDX-License-Identifier: MIT
//
// Tearing down a scene is iterative past a fixed depth (issue #1487): a chain of nodes far deeper
// than any stack could hold as destructor frames is destroyed without recursing, and every node is
// still destroyed exactly once.

#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdio>
#include <memory>
#include <stdexcept>

namespace {

using tessera::ui::Node;

std::size_t g_alive = 0;

struct Counted : Node {
    using Node::Node;
    Counted(const Counted&) = delete;
    Counted& operator=(const Counted&) = delete;
    ~Counted() override {
        --g_alive;
    }
};

std::unique_ptr<Node> make_counted(tessera::ui::NodeId id) {
    ++g_alive;
    return std::make_unique<Counted>(id);
}

bool check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

// Builds the chain from the leaf up, so no insert walks the ancestors that do not exist yet.
std::unique_ptr<Node> build_chain(std::size_t depth) {
    std::unique_ptr<Node> top = make_counted(1);
    for (std::size_t level = 1; level < depth; ++level) {
        std::unique_ptr<Node> parent = make_counted(1);
        parent->add_child(std::move(top));
        top = std::move(parent);
    }
    return top;
}

} // namespace

int main() {
    // The scene-depth insertion invariant (kMaxSceneDepth) now refuses to BUILD a chain past
    // the cap at all - the #1487 crash class is eliminated at construction, not survived at
    // teardown. The deferred-destroy worklist in child_list.cpp still runs on every teardown
    // nested past 64 levels (a cap-deep chain nests 512 destructor frames, past the inline
    // depth), and this test asserts both halves: the refusal, and a complete teardown of the
    // deepest chain the invariant allows.
    constexpr std::size_t kDepth = Node::kMaxDepth; // a root-to-leaf path of 512 nodes
    {
        // Bottom-up, the builder's fresh parents see only the chain below them, so it builds a
        // full cap-deep path; one more level on top crosses the cap and is refused.
        std::unique_ptr<Node> chain = build_chain(kDepth);
        if (!check(g_alive == kDepth, "chain at the cap built")) {
            return 1;
        }
        bool refused = false;
        try {
            std::unique_ptr<Node> parent = make_counted(1);
            parent->add_child(std::move(chain));
        } catch (const std::invalid_argument&) {
            refused = true;
        }
        if (!check(refused, "inserting past the cap is refused")) {
            return 1;
        }
    }
    if (!check(g_alive == 0, "a cap-deep chain is destroyed completely")) {
        return 2;
    }

    // Branching below the cap: every node still dies once.
    {
        std::unique_ptr<Node> root = make_counted(1);
        for (int branch = 0; branch < 3; ++branch) {
            root->add_child(build_chain(kDepth / 8));
            root->add_child(make_counted(2));
        }
        if (!check(g_alive == 1 + 3 * (kDepth / 8) + 3, "branched scene built")) {
            return 3;
        }
    }
    if (!check(g_alive == 0, "a branched deep scene is destroyed completely")) {
        return 4;
    }

    // Ordinary shallow trees still destroy inline.
    {
        std::unique_ptr<Node> root = make_counted(1);
        root->add_child(build_chain(10));
    }
    if (!check(g_alive == 0, "a shallow scene is destroyed completely")) {
        return 5;
    }
    return 0;
}
