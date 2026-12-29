// SPDX-License-Identifier: MIT
//
// The in-app drag session (ADR-091, docs/specs/drag-and-drop-v1.md): pointer, touch and keyboard
// lifts, targeting by group, cancel, edge autoscroll and the input pump's report of what fired.
// Headless and deterministic: hand-placed boxes, a manual clock, no GPU.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <memory>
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

ui::Node& child(ui::Node& parent, std::uint64_t id, float x, float y, float width, float height) {
    ui::Node& node = parent.add_child(std::make_unique<ui::Node>(id));
    node.set_bounds({x, y, width, height});
    return node;
}

ui::InputEvent pointer(ui::InputEventType type, float x, float y,
                       ui::PointerKind kind = ui::PointerKind::Mouse, double time = 0.0) {
    ui::InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.pointer_id = 1;
    event.pointer_kind = kind;
    event.button = ui::PointerButton::Left;
    event.is_primary = true;
    event.timestamp_s = time;
    return event;
}

ui::InputEvent key_event(std::uint32_t code, bool down = true) {
    ui::InputEvent event;
    event.type = down ? ui::InputEventType::KeyDown : ui::InputEventType::KeyUp;
    event.key = code;
    return event;
}

void count(void* user, const ui::Event& /*event*/) {
    ++*static_cast<int*>(user);
}

void record(void* user, std::string_view text) {
    static_cast<std::vector<std::string>*>(user)->emplace_back(text);
}

// Three 100x40 rows stacked from the top, each a source and a target of the group "g", and a fourth
// box that accepts another group.
struct Board {
    Board() {
        root.set_bounds({0, 0, 400, 400});
        for (int i = 0; i < 3; ++i) {
            ui::Node& node = child(root, 10 + static_cast<std::uint64_t>(i), 0,
                                   40.0f * static_cast<float>(i), 100, 40);
            node.set_focusable(true);
            rows[i] = &node;
            sources[i].node = &node;
            sources[i].node_id = node.id();
            sources[i].id = std::string(1, static_cast<char>('a' + i));
            sources[i].group = "g";
            targets[i].node = &node;
            targets[i].node_id = node.id();
            targets[i].group = "g";
            router.drag().add(sources[i]);
            router.drag().add(targets[i]);
        }
        ui::Node& other_node = child(root, 20, 200, 0, 100, 40);
        other.node = &other_node;
        other.node_id = other_node.id();
        other.group = "elsewhere";
        router.drag().add(other);
        router.drag().set_announcer(&record, &spoken);
    }

    void send(const ui::InputEvent& event) {
        (void)router.dispatch(root, event);
    }
    // Press at the source row, then move past the threshold to (x, y).
    void drag_to(int source, float x, float y) {
        const float from = 40.0f * static_cast<float>(source) + 20.0f;
        send(pointer(ui::InputEventType::PointerDown, 50, from));
        send(pointer(ui::InputEventType::PointerMove, x, y));
    }
    [[nodiscard]] std::vector<std::uint32_t> take_fired() {
        std::vector<std::uint32_t> fired(router.drag().fired().begin(),
                                         router.drag().fired().end());
        router.drag().clear_fired();
        return fired;
    }

    ui::Node root{1};
    ui::Node* rows[3]{};
    ui::DragSource sources[3];
    ui::DropTarget targets[3];
    ui::DropTarget other;
    std::vector<std::string> spoken;
    ui::InputRouter router;
};

void test_pointer_drag_and_drop() {
    Board board;
    int clicks = 0;
    board.rows[0]->bind_event(ui::EventType::Click, &count, &clicks);

    board.send(pointer(ui::InputEventType::PointerDown, 50, 20));
    board.send(pointer(ui::InputEventType::PointerMove, 54, 22));
    check(!board.router.drag().dragging(), "under 8 px nothing lifts");
    board.send(pointer(ui::InputEventType::PointerMove, 60, 110));
    check(board.router.drag().dragging(), "past the threshold the row lifts");
    check(board.sources[0].dragging, "the source reports dragging");
    check(board.targets[2].over, "the row under the pointer is over");
    check(board.rows[0]->has_transform(), "the lifted row follows the pointer");
    check(board.rows[0]->world_bounds().y > 80.0f, "it moved down with the pointer");
    check(board.rows[0]->z_index() == ui::DragSession::kDragZIndex, "and paints above");

    board.send(pointer(ui::InputEventType::PointerUp, 60, 110));
    check(!board.router.drag().dragging(), "the release ends the drag");
    check(!board.rows[0]->has_transform() && board.rows[0]->z_index() == 0,
          "the row is back in place");
    const auto fired = board.take_fired();
    check(fired.size() == 3 && fired[0] == board.sources[0].binding(ui::DragEventKind::Start) &&
              fired[1] == board.sources[0].binding(ui::DragEventKind::End) &&
              fired[2] == board.targets[2].binding(ui::DragEventKind::Drop),
          "start, then end, then the target's drop");
    check(board.targets[2].drop_id == "a" && board.targets[2].drop_x == 60.0f &&
              board.targets[2].drop_y == 30.0f,
          "the drop carries the id and the local point");
    check(board.sources[0].dropped && !board.sources[0].dragging, "the source was dropped");
    check(clicks == 0, "a drag does not click");
    check(!board.spoken.empty() && board.spoken.front() == "Picked up a", "the lift is announced");

    // A press without movement is still a click.
    board.send(pointer(ui::InputEventType::PointerDown, 50, 20));
    board.send(pointer(ui::InputEventType::PointerUp, 50, 20));
    check(clicks == 1, "an unmoved press clicks");
    check(board.take_fired().empty(), "and fires no drag callback");
}

void test_group_disabled_and_outside() {
    Board board;
    board.drag_to(0, 250, 20);
    check(board.router.drag().dragging() && !board.other.over, "another group does not accept");
    board.send(pointer(ui::InputEventType::PointerUp, 250, 20));
    auto fired = board.take_fired();
    check(fired.size() == 2 && !board.sources[0].dropped, "a drop on nothing only ends the drag");

    board.targets[1].disabled = true;
    board.drag_to(0, 50, 60);
    check(!board.targets[1].over, "a disabled target does not accept");
    board.send(pointer(ui::InputEventType::PointerUp, 50, 60));
    (void)board.take_fired();

    board.sources[0].disabled = true;
    board.drag_to(0, 50, 110);
    check(!board.router.drag().dragging(), "a disabled source does not lift");
}

void test_cancel_paths() {
    for (int path = 0; path < 3; ++path) {
        Board board;
        board.drag_to(0, 50, 110);
        if (path == 0) {
            board.send(key_event(ui::key::kEscape));
        } else if (path == 1) {
            ui::InputEvent blur;
            blur.type = ui::InputEventType::Blur;
            board.send(blur);
        } else {
            board.send(pointer(ui::InputEventType::PointerCancel, 50, 110));
        }
        check(!board.router.drag().dragging(), "Escape, blur and pointer cancel all cancel");
        check(!board.rows[0]->has_transform(), "the row is restored");
        check(!board.targets[2].over && !board.sources[0].dropped, "nothing was dropped");
        const auto fired = board.take_fired();
        check(fired.size() == 2 && fired[1] == board.sources[0].binding(ui::DragEventKind::End),
              "a cancel reports the end and no drop");
        board.send(pointer(ui::InputEventType::PointerUp, 50, 110));
        check(board.take_fired().empty(), "the release after a cancel does nothing");
    }
}

void test_text_field_keeps_its_drag() {
    Board board;
    ui::Node& field = child(*board.rows[0], 30, 0, 0, 80, 40);
    field.set_element_kind(ui::ElementKind::TextInput);
    board.drag_to(0, 20, 110);
    check(!board.router.drag().dragging(),
          "a text field inside a source selects, it does not drag");
}

void test_keyboard_drag() {
    Board board;
    int clicks = 0;
    board.rows[0]->bind_event(ui::EventType::Click, &count, &clicks);
    board.router.focus_manager().set_root(board.root);
    (void)board.router.focus_manager().request_focus(board.rows[0]);

    board.send(key_event(ui::key::kSpace));
    board.send(key_event(ui::key::kSpace, false));
    check(board.router.drag().keyboard(), "Space lifts the focused source");
    board.send(key_event(ui::key::kArrowDown));
    check(board.targets[1].over, "Down goes to the next target");
    board.send(key_event(ui::key::kArrowDown));
    check(board.targets[2].over, "and the one after");
    board.send(key_event(ui::key::kArrowDown));
    check(board.targets[1].over, "wrapping skips the source itself");
    board.send(key_event(ui::key::kArrowUp));
    check(board.targets[2].over, "Up goes back");
    board.send(key_event(ui::key::kSpace));
    board.send(key_event(ui::key::kSpace, false));
    check(!board.router.drag().dragging(), "Space drops");
    check(board.targets[2].drop_id == "a" && board.targets[2].drop_y == 20.0f,
          "a keyboard drop reports the target's centre");
    check(board.take_fired().size() == 3, "start, end and drop");
    check(clicks == 0, "neither Space clicks the source");

    board.send(key_event(ui::key::kSpace));
    board.send(key_event(ui::key::kSpace, false));
    board.send(key_event(ui::key::kEscape));
    check(!board.router.drag().dragging() && !board.sources[0].dropped, "Escape cancels");
}

void test_removed_source_ends_quietly() {
    Board board;
    board.drag_to(0, 50, 110);
    (void)board.take_fired();
    board.router.drag().remove(board.sources[0]);
    check(!board.router.drag().dragging() && board.take_fired().empty(),
          "a source that unregisters mid drag ends it without callbacks");
    board.send(pointer(ui::InputEventType::PointerUp, 50, 110));
    check(!board.targets[2].over, "no target stays over");
}

struct PumpFixture {
    PumpFixture() {
        root.set_bounds({0, 0, 200, 200});
        list = &child(root, 2, 0, 0, 100, 100);
        list->set_scrollable_y(true);
        list->set_content_size(100, 400);
        for (int i = 0; i < 10; ++i) {
            ui::Node& row = child(*list, 10 + static_cast<std::uint64_t>(i), 0,
                                  40.0f * static_cast<float>(i), 100, 40);
            if (i == 0) {
                first = &row;
            }
        }
        source.node = first;
        source.node_id = first->id();
        source.id = "a";
        pump.router().drag().add(source);
        pump.enable_gestures();
        pump.set_post_dispatch(
            [](void* user, ui::InputRouter&, std::span<const ui::BindingId> batch) {
                auto& log = *static_cast<std::vector<ui::BindingId>*>(user);
                log.insert(log.end(), batch.begin(), batch.end());
            },
            &fired);
    }

    void step(const ui::InputEvent& event) {
        (void)pump.queue().push(event);
        (void)pump.pump(root, loop);
    }
    void idle(int frames) {
        for (int i = 0; i < frames; ++i) {
            clock.advance(1.0 / 60.0);
            (void)pump.pump(root, loop);
        }
    }

    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    ui::Node root{1};
    ui::Node* list = nullptr;
    ui::Node* first = nullptr;
    ui::DragSource source;
    ui::InputPump pump;
    std::vector<ui::BindingId> fired;
};

void test_mouse_drag_does_not_pan_and_autoscrolls() {
    PumpFixture fixture;
    fixture.step(pointer(ui::InputEventType::PointerDown, 50, 20));
    fixture.step(pointer(ui::InputEventType::PointerMove, 50, 50));
    check(fixture.source.dragging, "the pump lifts the row");
    check(fixture.list->scroll_y() == 0.0f, "the drag does not pan the list");
    check(fixture.fired.size() == 1 &&
              fixture.fired[0] == fixture.source.binding(ui::DragEventKind::Start),
          "the pump reports the start callback");

    fixture.step(pointer(ui::InputEventType::PointerMove, 50, 97));
    fixture.idle(10);
    const float scrolled = fixture.list->scroll_y();
    check(scrolled > 20.0f, "holding at the bottom edge scrolls with no input");
    check(fixture.first->world_bounds().y > 60.0f, "the lifted row stays under the pointer");

    fixture.step(pointer(ui::InputEventType::PointerMove, 50, 50));
    const float settled = fixture.list->scroll_y();
    fixture.idle(5);
    check(fixture.list->scroll_y() == settled, "away from the edge it stops");

    fixture.step(pointer(ui::InputEventType::PointerUp, 50, 50));
    fixture.idle(2);
    check(fixture.list->scroll_y() == settled, "a release flings nothing");
}

void test_touch_lifts_by_long_press() {
    PumpFixture fixture;
    fixture.step(pointer(ui::InputEventType::PointerDown, 50, 20, ui::PointerKind::Touch, 0.0));
    fixture.pump.tick(0.2);
    check(!fixture.source.dragging, "a short hold does not lift");
    fixture.pump.tick(0.6);
    check(fixture.source.dragging, "a long press lifts");
    check(fixture.fired.size() == 1, "and reports the start from the tick");
    fixture.step(pointer(ui::InputEventType::PointerMove, 50, 60, ui::PointerKind::Touch, 0.7));
    check(fixture.list->scroll_y() == 0.0f, "a lifted touch drag does not scroll");
    fixture.step(pointer(ui::InputEventType::PointerUp, 50, 60, ui::PointerKind::Touch, 0.8));
    check(!fixture.source.dragging, "the release ends it");
}

void test_touch_that_moves_scrolls() {
    PumpFixture fixture;
    fixture.step(pointer(ui::InputEventType::PointerDown, 50, 35, ui::PointerKind::Touch, 0.0));
    fixture.step(pointer(ui::InputEventType::PointerMove, 50, 20, ui::PointerKind::Touch, 0.05));
    fixture.step(pointer(ui::InputEventType::PointerMove, 50, 5, ui::PointerKind::Touch, 0.1));
    check(!fixture.source.dragging, "a swipe over a source does not lift");
    fixture.pump.tick(0.6);
    check(!fixture.source.dragging, "and no later long press does");
    check(fixture.list->scroll_y() > 0.0f, "it scrolls the list");
}

} // namespace

int main() {
    test_pointer_drag_and_drop();
    test_group_disabled_and_outside();
    test_cancel_paths();
    test_text_field_keeps_its_drag();
    test_keyboard_drag();
    test_removed_source_ends_quietly();
    test_mouse_drag_does_not_pan_and_autoscrolls();
    test_touch_lifts_by_long_press();
    test_touch_that_moves_scrolls();
    if (failures != 0) {
        tessera::testing::err() << "drag_drop: FAILED\n";
        return 1;
    }
    return 0;
}
