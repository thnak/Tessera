// SPDX-License-Identifier: MIT
//
// Headless interaction test of the library ScrollSpy composition (issue #1653): the generated
// `ScrollSpyDemo` wraps ten sections in a `<ScrollSpy>` (past the earlier eight-entry cap) and
// pins the list-loop navigation. Driving the scroll box with the engine's `scroll_to` emits a
// real `Scroll` event whose live offsets the spy reads, so the active `OutlineItem`
// (aria-current) follows; clicking an item routes back through the ref's `scrollTo`. No GPU, no
// clock (programmatic scroll is a jump).

#include "ScrollSpyDemo.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string aria(const ui::Node& node, std::string_view name) {
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return "<absent>";
}

bool has_class(const ui::Node& node, const std::string& name) {
    const std::string classes = " " + std::string(node.class_name()) + " ";
    return classes.find(" " + name + " ") != std::string::npos;
}

void collect_links(ui::Node& node, std::vector<ui::Node*>& out) {
    if (node.role() == "link") {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect_links(*child, out);
    }
}

void cover_window(ui::Node& node) {
    node.set_bounds({0, 0, 400, 200});
    for (const auto& child : node.children()) {
        cover_window(*child);
    }
}

ui::Node* find_scroll(ui::Node& node) {
    if (node.element_kind() == "Scroll") {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_scroll(*child)) {
            return found;
        }
    }
    return nullptr;
}

int active_index(const std::vector<ui::Node*>& links) {
    for (std::size_t index = 0; index < links.size(); ++index) {
        if (aria(*links[index], "aria-current") == "location") {
            return static_cast<int>(index);
        }
    }
    return -1;
}

} // namespace

int main() {
    ui::Node root{1000};
    ui::UpdateScheduler scheduler;
    scrollspy_demo::ScrollSpyDemo demo;
    demo.build(root);
    demo.apply_props();
    // The host's scheduler is what carries a handler's schedule_update() into the child
    // components' apply_state within the same frame (the window host attaches one per tree).
    demo.attach_scheduler(scheduler);

    std::vector<ui::Node*> links;
    collect_links(root, links);
    check(links.size() == 10, "ten OutlineItems render as links");
    if (links.size() != 10) {
        return 1;
    }
    ui::Node* scroll = find_scroll(root);
    check(scroll != nullptr, "the Scroll box renders");
    if (scroll == nullptr) {
        return 1;
    }

    // Window cover for the spy drive; the click drive below re-lays the nav column at its
    // real position (cover_window would put every ancestor at the origin and win the hit).
    cover_window(root);
    // The scroll box: 400x200 viewport over 1200px of content, so the offsets 0..1000 are all
    // reachable and 1000 is the end.
    scroll->set_bounds({0, 0, 400, 200});
    scroll->set_content_size(400.0f, 1200.0f);

    const auto jump_to = [&](float y) {
        ui::scroll_to(*scroll, 0.0f, y);
        scheduler.flush();
    };

    // scroll_to is a no-op (and emits nothing) when the offset does not change, so seed the
    // spy by moving away and back: the second event lands on the first section.
    jump_to(50.0f);
    jump_to(0.0f);
    check(active_index(links) == 0, "offset 0 activates the first section");
    jump_to(350.0f);
    check(active_index(links) == 3, "offset past the fourth top activates the fourth section");
    check(has_class(*links[3], "tol-on") && !has_class(*links[2], "tol-on"),
          "the active item carries tol-on only");
    jump_to(850.0f);
    check(active_index(links) == 8, "offset past the ninth top activates the ninth section");
    jump_to(950.0f);
    check(active_index(links) == 9, "the tenth section past the eight-entry cap activates");
    jump_to(1000.0f);
    check(active_index(links) == 9, "the content end keeps the last section active");
    jump_to(50.0f);
    check(active_index(links) == 0, "scrolling back up reactivates the first section");

    // Clicking an item scrolls to its section through the ref and marks it active. The root is
    // taller than the scroll viewport so the tenth nav link sits inside the hit area.
    ui::InputRouter router;
    router.focus_manager().set_root(root);
    root.set_bounds({0, 0, 400, 500});
    scroll->set_bounds({0, 1000, 400, 200});
    float host_y = 10.0f;
    for (ui::Node* link : links) {
        // The component host wraps each item; both cover the item, so a hit at its centre
        // finds that item (the Button runtime fixture's arrangement).
        if (ui::Node* host = link->parent()) {
            host->set_bounds({10, host_y, 120, 32});
        }
        link->set_bounds({0, 0, 120, 32});
        for (const auto& child : link->children()) {
            child->set_bounds({0, 0, 120, 32});
        }
        host_y += 40.0f;
    }
    ui::InputEvent down;
    down.type = ui::InputEventType::PointerDown;
    down.x = 20.0f;
    down.y = 386.0f;
    down.pointer_id = 1;
    down.pointer_kind = ui::PointerKind::Mouse;
    down.button = ui::PointerButton::Left;
    down.is_primary = true;
    router.dispatch(root, down);
    ui::InputEvent up = down;
    up.type = ui::InputEventType::PointerUp;
    router.dispatch(root, up);
    scheduler.flush();
    check(scroll->scroll_y() == 900.0f, "clicking the tenth item scrolls to its top (900)");
    check(active_index(links) == 9, "the click marks the tenth section active");

    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "library scrollspy runtime: ok\n";
    return 0;
}
