// SPDX-License-Identifier: MIT
//
// The Voyage codegen gaps end to end: the generated component computes the `Math` calls as a
// browser does and keeps `tabIndex={expr}` in step with state.

#include "Gaps.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"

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

void click(demo::Gaps& view, ui::Node& node) {
    ui::Event event;
    event.type = ui::EventType::Click;
    (void)node.run_event_bindings(event);
    view.update();
}

std::string text_of(const ui::Node& node) {
    return node.paint_data() ? std::string(node.paint_data()->text) : std::string("<none>");
}

} // namespace

int main() {
    demo::Gaps view;
    ui::Node root{900};
    view.build(root);
    view.mount();
    ui::Node& box = *root.children()[0];
    // near, Math.round(raw), three tabs (inside the list), the button and the scroller.
    check(text_of(*box.children()[0]) == "-2",
          "Math.round(-2.5) is -2: " + text_of(*box.children()[0]));
    check(text_of(*box.children()[1]) == "3",
          "Math.round(2.5) is 3: " + text_of(*box.children()[1]));
    const auto count = box.children().size();
    ui::Node& first = *box.children()[count - 3];
    ui::Node& deck = *box.children()[count - 2];
    ui::Node& numbers = *box.children()[count - 1];
    const char* const expected[] = {"7", "10", "-14", "7", "-7", "2.5", "c", "3 km"};
    for (std::size_t i = 0; i < 8; ++i) {
        const std::string got = text_of(*numbers.children()[i]);
        check(got == expected[i], "Math value " + std::to_string(i) + ": " + got);
    }
    ui::Node& tab_a = *box.children()[2];
    ui::Node& tab_b = *box.children()[3];
    check(tab_a.focusable() && tab_a.tab_index() == 0, "the selected tab is in the Tab order");
    check(tab_b.focusable() && tab_b.tab_index() == -1, "another tab is not");
    check(first.tab_index() == 0, "the button follows the first tab");
    check(deck.focusable() && deck.tab_index() == 0, "a Scroll takes tabIndex");

    // A focused scroller takes the arrow keys, wherever the pointer is.
    root.set_bounds({0, 0, 200, 200});
    box.set_bounds({0, 0, 200, 200});
    deck.set_bounds({0, 0, 100, 100});
    deck.set_content_size(100, 500);
    ui::InputRouter router;
    check(router.focus_manager().request_focus(&deck), "the scroller takes focus");
    ui::InputEvent down;
    down.type = ui::InputEventType::KeyDown;
    down.key = ui::key::kArrowDown;
    router.dispatch(root, down);
    check(deck.scroll_y() > 0.0f, "ArrowDown scrolls the focused Scroll");

    click(view, tab_b);
    check(tab_a.tab_index() == -1 && tab_b.tab_index() == 0, "the roving order follows state");
    check(first.tab_index() == -1, "a dynamic View tabIndex follows state");

    click(view, box);
    // raw = 2.5 before the handler: round(3.5) + floor(2.5) + ceil(2.5) = 4 + 2 + 3.
    check(text_of(*box.children()[0]) == "9",
          "round, floor and ceil: " + text_of(*box.children()[0]));
    return failures == 0 ? 0 : 1;
}
