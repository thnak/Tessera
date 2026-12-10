// SPDX-License-Identifier: MIT
//
// The router resolves the previous hover target before it clears it, so a removed node is never
// dereferenced. While the scene's shape has not moved the remembered target is still the live node
// (the lookup by id walks every node of the scene, which is what made a pointer move cost more with
// every row); after a change it is found by id, and not at all once it is gone.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <memory>

namespace {

using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::Node;
using tessera::ui::style::has_state;
using tessera::ui::style::PseudoState;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "input_router_hover_target: " << message << "\n";
    }
    return condition;
}

InputEvent move_to(float x, float y) {
    InputEvent event;
    event.type = InputEventType::PointerMove;
    event.x = x;
    event.y = y;
    return event;
}

bool hovered(const Node& node) {
    return has_state(node.pseudo_state(), PseudoState::Hover);
}

bool hover_follows_the_target_across_structure_changes() {
    Node root(1);
    root.set_bounds({0, 0, 300, 100});
    Node& a = root.add_child(std::make_unique<Node>(2));
    a.set_bounds({0, 0, 100, 100});
    Node& b = root.add_child(std::make_unique<Node>(3));
    b.set_bounds({100, 0, 100, 100});
    InputRouter router;
    router.dispatch(root, move_to(10, 10));
    router.dispatch(root, move_to(150, 10));
    bool ok =
        expect(!hovered(a) && hovered(b), "an unchanged scene moves the hover to the next target");
    Node& c = root.add_child(std::make_unique<Node>(4));
    c.set_bounds({200, 0, 50, 100});
    router.dispatch(root, move_to(210, 10));
    ok = ok && expect(!hovered(b) && hovered(c),
                      "a scene that gained a node still clears the previous target");
    router.dispatch(root, move_to(210, 10)); // settles the shape the router remembers
    std::unique_ptr<Node> removed = root.remove_child(c);
    removed.reset(); // the hovered node is gone: the router must not read it
    router.dispatch(root, move_to(10, 10));
    return ok && expect(hovered(a) && router.hovered() == &a,
                        "hover moves on after the hovered node was destroyed");
}

bool pointer_leaving_the_scene_clears_the_target() {
    Node root(1);
    root.set_bounds({0, 0, 100, 100});
    Node& a = root.add_child(std::make_unique<Node>(2));
    a.set_bounds({0, 0, 100, 100});
    InputRouter router;
    router.dispatch(root, move_to(10, 10));
    router.dispatch(root, move_to(500, 500));
    return expect(!hovered(a) && router.hovered() == nullptr,
                  "a move outside the scene clears the remembered target");
}

} // namespace

int main() {
    bool ok = true;
    ok = hover_follows_the_target_across_structure_changes() && ok;
    ok = pointer_leaving_the_scene_clears_the_target() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "input_router_hover_target: ok\n";
    return 0;
}
