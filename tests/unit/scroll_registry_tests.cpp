// SPDX-License-Identifier: MIT
//
// The scroll registry (include/tessera/ui/scene/scroll_registry.hpp): the frame's scroll stepping
// visits the scroll containers of the scene, not every node, and steps them exactly as the
// whole-tree walks did.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "tessera/ui/scene/scroll_registry.hpp"
#include "tessera/ui/scene/scrollbar.hpp"

#include <cstddef>
#include <memory>
#include <vector>

namespace {

using tessera::ui::Node;
namespace registry = tessera::ui::scroll_registry;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scroll_registry: " << message << "\n";
    }
    return condition;
}

// A page with `rows` plain nodes and two scroll containers among them.
struct Scene {
    Node root{1};
    Node* first = nullptr;
    Node* second = nullptr;
    explicit Scene(int rows) {
        root.set_bounds({0, 0, 400, 400});
        for (int i = 0; i < rows; ++i) {
            Node& row = root.add_child(std::make_unique<Node>(static_cast<std::uint64_t>(10 + i)));
            row.set_bounds({0, 10.0f * static_cast<float>(i), 400, 10});
            row.add_child(std::make_unique<Node>(static_cast<std::uint64_t>(100000 + i)));
            if (i == rows / 3) {
                first = &row;
            }
            if (i == 2 * rows / 3) {
                second = &row;
            }
        }
        for (Node* scroller : {first, second}) {
            scroller->set_bounds({0, scroller->bounds().y, 400, 100});
            scroller->set_scrollable_y(true);
            scroller->set_scrollbar_state(0.0f, 0.0f, false);
            scroller->set_content_size(400, 1000);
        }
    }
};

bool only_scroll_containers_register() {
    Scene scene(3000);
    std::vector<Node*> found;
    registry::collect_under(scene.root, found);
    return expect(found.size() == 2, "two containers among 6,000 nodes") &&
           expect((found[0] == scene.first && found[1] == scene.second) ||
                      (found[0] == scene.second && found[1] == scene.first),
                  "and they are the right two");
}

bool the_span_steps_match_the_whole_tree_walks() {
    Scene walked(300);
    Scene listed(300);
    for (Scene* scene : {&walked, &listed}) {
        scene->first->set_scroll_animation_target(0.0f, 300.0f, 0.1f, 0.0f);
        scene->second->set_scrollbar_state(1.0f, 0.2f, false);
    }
    std::vector<Node*> nodes;
    bool ok = true;
    for (int step = 0; step < 30; ++step) {
        const std::size_t moving_walk =
            tessera::ui::advance_scroll_animations(walked.root, 1.0 / 60.0) +
            tessera::ui::advance_scroll_motions(walked.root, 1.0 / 60.0);
        const auto bars_walk = tessera::ui::advance_scrollbars_activity(walked.root, 1.0 / 60.0);
        registry::collect_under(listed.root, nodes);
        const std::size_t moving_list = tessera::ui::advance_scroll_animations(nodes, 1.0 / 60.0) +
                                        tessera::ui::advance_scroll_motions(nodes, 1.0 / 60.0);
        const auto bars_list = tessera::ui::advance_scrollbars_activity(nodes, 1.0 / 60.0);
        ok = ok && moving_walk == moving_list && bars_walk.fading == bars_list.fading &&
             bars_walk.holding == bars_list.holding && bars_walk.pinned == bars_list.pinned &&
             walked.first->scroll_y() == listed.first->scroll_y() &&
             walked.second->scrollbar_alpha() == listed.second->scrollbar_alpha();
    }
    return expect(ok, "the listed steps equal the walked steps frame by frame") &&
           expect(listed.first->scroll_y() > 100.0f, "the smooth scroll moved");
}

bool inert_nodes_leave_and_dead_nodes_are_forgotten() {
    const std::size_t before = registry::size();
    {
        Scene scene(60);
        std::vector<Node*> nodes;
        registry::collect_under(scene.root, nodes);
        const bool joined = registry::size() == before + 2;
        scene.second->set_scrollable_y(false);
        registry::collect_under(scene.root, nodes);
        const bool pruned = nodes.size() == 1 && registry::size() == before + 1;
        if (!expect(joined, "a scrollable node joins") ||
            !expect(pruned, "a node that is neither scrollable nor active leaves")) {
            return false;
        }
    }
    return expect(registry::size() == before, "destroying the scene forgets its containers");
}

bool a_node_outside_the_root_is_not_returned() {
    Scene one(30);
    Scene other(30);
    std::vector<Node*> nodes;
    registry::collect_under(one.root, nodes);
    return expect(nodes.size() == 2 && nodes[0] != other.first && nodes[1] != other.second,
                  "another scene's containers are not stepped by this scene");
}

} // namespace

int main() {
    bool ok = true;
    ok = only_scroll_containers_register() && ok;
    ok = the_span_steps_match_the_whole_tree_walks() && ok;
    ok = inert_nodes_leave_and_dead_nodes_are_forgotten() && ok;
    ok = a_node_outside_the_root_is_not_returned() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "scroll_registry: ok\n";
    return 0;
}
