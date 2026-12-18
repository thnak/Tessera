// SPDX-License-Identifier: MIT
//
// Headless interaction test of the library Carousel (issue #1617, docs/specs/components/
// Carousel.md): the generated `CarouselDemo` wraps four items in a three-page `<Carousel>`. The
// scroll box is 300x200 over 900 px of content; `useElementSize` (fed by the committed layout read
// model) gives the press before the first scroll a real 300 px step, the ref's `scrollBy` pages
// and `scrollTo` jumps to a page dot, and the live `ScrollEvent` offsets drive the edge buttons
// and the active `PageControl` dot. No GPU, no clock (programmatic scroll is a jump).

#include "CarouselDemo.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/behavior/host_services.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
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

void collect_all(ui::Node& node, std::vector<ui::Node*>& out) {
    out.push_back(&node);
    for (const auto& child : node.children()) {
        collect_all(*child, out);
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

ui::Node* by_button(ui::Node& root, std::string_view label) {
    if (root.role() == "button" && aria(root, "aria-label") == label) {
        return &root;
    }
    for (const auto& child : root.children()) {
        if (ui::Node* found = by_button(*child, label)) {
            return found;
        }
    }
    return nullptr;
}

ui::Node* by_group(ui::Node& root, std::string_view label) {
    if (root.role() == "group" && aria(root, "aria-label") == label) {
        return &root;
    }
    for (const auto& child : root.children()) {
        if (ui::Node* found = by_group(*child, label)) {
            return found;
        }
    }
    return nullptr;
}

void reset_bounds(ui::Node& node) {
    node.set_bounds({0, 0, 0, 0});
    for (const auto& child : node.children()) {
        reset_bounds(*child);
    }
}

// One click on `target`: only its ancestor chain and the target cover the hit area, so no sibling
// steals the point. The scroll box keeps a real 300 px viewport width (a strip at the top) so the
// synchronous scroll listener sees the real scrollport.
void click(ui::Node& root, ui::InputRouter& router, ui::Node& target, ui::Node& scroll) {
    reset_bounds(root);
    root.set_bounds({0, 0, 400, 300});
    scroll.set_bounds({0, 0, 300, 50});
    for (ui::Node* ancestor = target.parent(); ancestor != nullptr; ancestor = ancestor->parent()) {
        if (ancestor != &root) {
            ancestor->set_bounds({0, 0, 400, 300});
        }
    }
    target.set_bounds({0, 100, 400, 100});
    ui::InputEvent down;
    down.type = ui::InputEventType::PointerDown;
    down.x = 200.0f;
    down.y = 150.0f;
    down.pointer_id = 1;
    down.pointer_kind = ui::PointerKind::Mouse;
    down.button = ui::PointerButton::Left;
    down.is_primary = true;
    router.dispatch(root, down);
    ui::InputEvent up = down;
    up.type = ui::InputEventType::PointerUp;
    router.dispatch(root, up);
}

struct Fixture {
    Fixture() {
        demo.build(root);
        demo.apply_props();
        demo.attach_scheduler(scheduler);
        scroll = find_scroll(root);
        check(scroll != nullptr, "the Scroll box renders");
        if (scroll == nullptr) {
            return;
        }
        scroll->set_bounds({0, 0, 300, 200});
        scroll->set_content_size(900.0f, 200.0f);
        std::vector<ui::layout::LayoutBox> boxes;
        boxes.push_back(ui::layout::LayoutBox{root.id(), {0, 0, 400, 300}});
        boxes.push_back(ui::layout::LayoutBox{scroll->id(), {0, 0, 300, 200}});
        model.publish(ui::layout::LayoutResult{std::move(boxes)}, 1.0f);
        host.layout = &model;
        router.set_host_services(&host);
        router.focus_manager().set_root(root);
        demo.attach_behaviors(router);
        // The behavior attached with the real 300 px width; refresh the component's bindings so
        // the press before the first scroll already reads it.
        demo.child_1().update();
        scheduler.flush();
    }

    ~Fixture() {
        demo.detach_behaviors();
    }

    void settle() {
        scheduler.flush();
    }

    void press(ui::Node* button) {
        check(button != nullptr, "the button exists");
        if (button == nullptr) {
            return;
        }
        click(root, router, *button, *scroll);
        settle();
    }

    void jump(float x) {
        if (scroll != nullptr) {
            ui::scroll_to(*scroll, x, 0.0f);
            settle();
        }
    }

    int active_page() {
        for (int page = 1; page <= 3; ++page) {
            ui::Node* dot = by_button(root, "Page " + std::to_string(page) + " of 3");
            if (dot != nullptr && aria(*dot, "aria-current") == "page") {
                return page;
            }
        }
        return -1;
    }

    ui::Node root{1000};
    carousel_demo::CarouselDemo demo;
    ui::UpdateScheduler scheduler;
    ui::InputRouter router;
    ui::layout::LayoutReadModel model;
    ui::behavior::Services host;
    ui::Node* scroll = nullptr;
};

} // namespace

int main() {
    {
        Fixture f;
        check(f.scroll != nullptr, "the fixture built a scroll box");
        if (f.scroll == nullptr) {
            return 1;
        }
        check(by_group(f.root, "Gallery pages") != nullptr,
              "pageCount renders a PageControl group");
        for (int page = 1; page <= 3; ++page) {
            check(by_button(f.root, "Page " + std::to_string(page) + " of 3") != nullptr,
                  "page dot " + std::to_string(page) + " renders as a button");
        }
        check(f.active_page() == 1, "the first dot is current before any scroll");

        ui::Node* previous = by_button(f.root, "Previous");
        ui::Node* next = by_button(f.root, "Next");
        check(previous != nullptr && next != nullptr, "the nav buttons render");
        check(previous != nullptr && aria(*previous, "aria-disabled") == "true",
              "Previous is disabled at the start edge");
        check(next != nullptr && aria(*next, "aria-disabled") == "false",
              "Next is enabled at the start edge");

        // The first press pages by the measured 300 px viewport width (not a zero width before
        // the first scroll event).
        f.press(next);
        check(f.scroll->scroll_x() == 300.0f, "Next pages by one measured viewport (300)");
        check(f.active_page() == 2, "the second dot is current at offset 300");
        check(aria(*previous, "aria-disabled") == "false", "Previous enables once past the start");

        // Scrolling within a page keeps the active dot and does not move the offset.
        f.jump(350.0f);
        check(f.active_page() == 2, "offset 350 stays on the second page");
        f.jump(300.0f);
        check(f.active_page() == 2, "back at 300 the second page is active");

        f.press(next);
        check(f.scroll->scroll_x() == 600.0f, "Next pages to the end (600)");
        check(f.active_page() == 3, "the third dot is current at offset 600");
        check(aria(*next, "aria-disabled") == "true", "Next disables at the end edge");
        f.press(next);
        check(f.scroll->scroll_x() == 600.0f, "a disabled Next does not move");

        // A page dot jumps straight to its page through the ref's scrollTo.
        f.press(by_button(f.root, "Page 1 of 3"));
        check(f.scroll->scroll_x() == 0.0f, "dot 1 scrolls to offset 0");
        check(f.active_page() == 1, "the first dot is current after selecting it");
        f.press(previous);
        check(f.scroll->scroll_x() == 0.0f, "a disabled Previous does not move");
        f.press(by_button(f.root, "Page 2 of 3"));
        check(f.scroll->scroll_x() == 300.0f, "dot 2 scrolls to offset 300");
        check(f.active_page() == 2, "the second dot is current after selecting it");
    }
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "library carousel runtime: ok\n";
    return 0;
}
