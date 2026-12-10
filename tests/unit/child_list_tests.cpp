// SPDX-License-Identifier: MIT

// `ChildList` (include/tessera/ui/scene/child_list.hpp): the 16-byte owned-children list that
// replaced `std::vector<std::unique_ptr<Node>>`. It is mutated only through `Node`, so the checks
// go through add_child / insert_child / remove_child and compare against a plain vector of the same
// pointers after every step, including growth past several doublings and the destruction of every
// child with the parent.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/child_list.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <memory>
#include <span>
#include <vector>

namespace {

using tessera::ui::ChildList;
using tessera::ui::Node;

int g_alive = 0;

// Counts live instances, so a leak or a double destroy in the list shows up as a wrong count.
class Counted final : public Node {
public:
    explicit Counted(tessera::ui::NodeId id)
        : Node(id) {
        ++g_alive;
    }
    ~Counted() override {
        --g_alive;
    }
};

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "child_list: " << message << "\n";
    }
    return condition;
}

bool same_as(const Node& parent, const std::vector<const Node*>& expected) {
    const ChildList& list = parent.children();
    if (list.size() != expected.size() || list.empty() != expected.empty()) {
        return false;
    }
    for (std::size_t i = 0; i < expected.size(); ++i) {
        if (list[i].get() != expected[i]) {
            return false;
        }
    }
    const std::span<const std::unique_ptr<Node>> view = list;
    return view.size() == expected.size() &&
           list.end() - list.begin() == std::ptrdiff_t(expected.size());
}

bool grows_and_keeps_order() {
    Node parent(1);
    std::vector<const Node*> expected;
    for (tessera::ui::NodeId id = 2; id < 200; ++id) {
        Node& child = parent.add_child(std::make_unique<Counted>(id));
        expected.push_back(&child);
        if (!same_as(parent, expected)) {
            return false;
        }
    }
    return expect(parent.children().front()->parent() == &parent &&
                      parent.children().back()->parent() == &parent,
                  "children point back at the parent");
}

bool inserts_at_every_position() {
    Node parent(1);
    std::vector<const Node*> expected;
    for (int round = 0; round < 40; ++round) {
        const std::size_t at = (std::size_t(round) * 7) % (expected.size() + 1);
        Node& child =
            parent.insert_child(at, std::make_unique<Counted>(tessera::ui::NodeId(100 + round)));
        expected.insert(expected.begin() + std::ptrdiff_t(at), &child);
        if (!same_as(parent, expected)) {
            return false;
        }
    }
    // Past the end clamps to an append, as it did on the vector.
    Node& tail = parent.insert_child(1000, std::make_unique<Counted>(900));
    expected.push_back(&tail);
    return same_as(parent, expected);
}

bool removes_from_every_position() {
    Node parent(1);
    std::vector<const Node*> expected;
    for (tessera::ui::NodeId id = 2; id < 60; ++id) {
        expected.push_back(&parent.add_child(std::make_unique<Counted>(id)));
    }
    while (!expected.empty()) {
        const std::size_t at = (expected.size() * 5 + 3) % expected.size();
        const Node* target = expected[at];
        std::unique_ptr<Node> taken = parent.remove_child(*target);
        if (!expect(taken.get() == target, "remove returns the child")) {
            return false;
        }
        expected.erase(expected.begin() + std::ptrdiff_t(at));
        if (!same_as(parent, expected)) {
            return false;
        }
    }
    return expect(parent.children().empty(), "emptied");
}

bool destroys_every_child_once() {
    {
        Node parent(1);
        for (tessera::ui::NodeId id = 2; id < 130; ++id) {
            parent.add_child(std::make_unique<Counted>(id));
        }
        Node& middle = parent.insert_child(10, std::make_unique<Counted>(500));
        std::unique_ptr<Node> gone = parent.remove_child(middle);
        gone.reset();
        if (!expect(g_alive == 128, "128 children alive before the parent goes")) {
            return false;
        }
    }
    return expect(g_alive == 0, "every child destroyed exactly once with its parent");
}

} // namespace

int main() {
    static_assert(sizeof(ChildList) == sizeof(void*) + 2 * sizeof(std::uint32_t) ||
                      sizeof(void*) == 8,
                  "the child list is a pointer and two 32-bit words");
    static_assert(sizeof(void*) != 8 || sizeof(ChildList) == 16, "16 bytes on a 64-bit target");
    if (!grows_and_keeps_order()) {
        return 1;
    }
    if (!inserts_at_every_position()) {
        return 2;
    }
    if (!removes_from_every_position()) {
        return 3;
    }
    if (!destroys_every_child_once()) {
        return 4;
    }
    return 0;
}
