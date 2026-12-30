// SPDX-License-Identifier: MIT

// Scene event payload records and generated event bindings (docs/design/scene-graph.md section 6):
// field mapping, the per-node binding cap, Target-phase ordering, read-only bindings and route-log
// equality when no binding is installed. No GPU.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/event_payloads.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdint>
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

void check_eq(std::string_view actual, std::string_view expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

std::size_t index_of(const std::vector<std::string>& log, std::string_view entry) {
    for (std::size_t i = 0; i < log.size(); ++i) {
        if (log[i] == entry) {
            return i;
        }
    }
    return log.size();
}

void test_payload_mapping() {
    ui::Event event;
    event.type = ui::EventType::PointerUp;
    event.x = 4.0f;
    event.y = 7.5f;
    event.pointer_id = 3;
    event.pointer_kind = ui::PointerKind::Pen;
    event.button = ui::PointerButton::Right;
    event.pressure = 0.25f;
    event.timestamp_s = 12.5;
    event.is_primary = true;
    event.modifiers = ui::Modifier::Shift | ui::Modifier::Control;

    const ui::PointerEventInfo pointer = ui::pointer_event_info(event);
    check(pointer.x == 4.0f && pointer.y == 7.5f, "pointer position maps");
    check(pointer.pointer_id == 3, "pointer id maps");
    check(pointer.pointer_kind == ui::PointerKind::Pen, "pointer kind maps");
    check(pointer.button == ui::PointerButton::Right, "pointer button maps");
    check(pointer.pressure == 0.25f && pointer.timestamp_s == 12.5, "pressure/timestamp map");
    check(pointer.is_primary, "primary flag maps");
    check(pointer.shift && pointer.ctrl && !pointer.alt && !pointer.meta, "modifiers map");

    const ui::ClickEvent click = ui::click_event(event);
    check(click.x == 4.0f && click.y == 7.5f && click.button == ui::PointerButton::Right,
          "click maps the pointer fields");

    // Issue #1729: the bound node's extent rides the node-space copy, so the payload carries
    // the denominator beside the position. A bare scene event has none (zero).
    check(pointer.width == 0.0f && pointer.height == 0.0f && click.width == 0.0f,
          "a scene event without a bound node carries no extent");
    event.box_width = 200.0f;
    event.box_height = 20.0f;
    check(ui::pointer_event_info(event).width == 200.0f &&
              ui::pointer_event_info(event).height == 20.0f,
          "pointer payload maps the bound-node extent");
    check(ui::click_event(event).width == 200.0f && ui::click_event(event).height == 20.0f,
          "click payload maps the bound-node extent");
    check(click.shift && click.ctrl, "click modifiers map");

    event.key = 0x1B;
    event.repeat = true;
    const ui::KeyEventInfo key = ui::key_event_info(event);
    check(key.key == 0x1B && key.code == 0, "key codepoint maps; physical code is not on Event");
    check(key.repeat, "key repeat maps");

    constexpr std::string_view kValue = "hello";
    // The event borrows its payload; `kValue` is a constexpr literal, so it outlives the read.
    event.set_text(kValue);
    event.selection_start = 1;
    event.selection_end = 4;
    const ui::TextChangeEvent change = ui::text_change_event(event);
    check_eq(change.value, kValue, "text value borrows the event payload");
    check_eq(change.target_value, kValue, "target.value equals value");
    check(change.selection_start == 1 && change.selection_end == 4, "selection maps");
    check_eq(ui::text_submit_event(event).value, kValue, "submit uses the text change record");

    event.scroll_x = -2.0f;
    event.scroll_y = 9.0f;
    event.scroll_offset_x = 12.0f;
    event.scroll_offset_y = 34.0f;
    event.scroll_viewport_width = 100.0f;
    event.scroll_viewport_height = 80.0f;
    event.scroll_content_width = 100.0f;
    event.scroll_content_height = 300.0f;
    const ui::ScrollEventInfo scroll = ui::scroll_event_info(event);
    check(scroll.offset_x == 12.0f && scroll.offset_y == 34.0f, "scroll offsets map");
    check(scroll.viewport_width == 100.0f && scroll.viewport_height == 80.0f,
          "scroll viewport maps");
    check(scroll.content_width == 100.0f && scroll.content_height == 300.0f,
          "scroll content extent maps");

    const ui::WheelEventInfo wheel = ui::wheel_event_info(event);
    check(wheel.delta_x == -2.0f && wheel.delta_y == 9.0f, "wheel deltas map from scroll_x/y");
    check(wheel.shift && wheel.ctrl && !wheel.alt && !wheel.meta, "wheel modifiers map");

    event.type = ui::EventType::LongPress;
    event.hold_duration_s = 0.75f;
    const ui::LongPressEventInfo held = ui::long_press_event_info(event);
    check(held.x == 4.0f && held.y == 7.5f && held.pointer_id == 3,
          "long press maps the pointer fields");
    check(held.pointer_kind == ui::PointerKind::Pen && held.button == ui::PointerButton::Right,
          "long press maps kind and button");
    check(held.duration == 0.75f && held.is_primary, "long press maps duration and primary");
    check(held.width == 200.0f && held.height == 20.0f, "long press maps the bound-node extent");
    check(held.shift && held.ctrl && !held.alt && !held.meta, "long press maps modifiers");

    const ui::FocusEventInfo focus = ui::focus_event_info(event);
    (void)focus;
    check_eq(ui::error_info(event).code, "", "error info is empty until the boundary slice");
}

void test_binding_capacity() {
    const auto handler = [](void*, const ui::Event&) {};
    ui::Node node(1);
    check(!node.bind_event(ui::EventType::PointerUp, nullptr), "a null handler is rejected");
    for (std::size_t i = 0; i < ui::Node::kMaxEventBindings; ++i) {
        check(node.bind_event(ui::EventType::PointerUp, handler),
              "bindings below the cap are accepted");
    }
    check(!node.bind_event(ui::EventType::KeyDown, handler),
          "a binding beyond the cap is rejected");
    check(node.event_bindings().size() == ui::Node::kMaxEventBindings, "the cap is stored");
    check(node.has_event_binding(ui::EventType::PointerUp), "has_event_binding sees the type");
    check(!node.has_event_binding(ui::EventType::KeyDown), "an unbound type is not reported");

    check(node.unbind_event(ui::EventType::PointerUp), "unbinding an installed type succeeds");
    check(!node.unbind_event(ui::EventType::KeyDown), "unbinding an absent type returns false");
    check(node.event_bindings().size() == ui::Node::kMaxEventBindings - 1,
          "unbind shrinks storage");
    node.clear_event_bindings();
    check(node.event_bindings().empty(), "clearing removes every binding");
    check(node.dirty() == ui::Dirty::Clean, "binding never marks a dirty domain");
}

// A node that writes every dispatched phase into a shared log so the route can be compared.
class Recorder : public ui::Node {
public:
    Recorder(ui::NodeId id, std::vector<std::string>* log)
        : ui::Node(id),
          log_(log) {}

    void on_event(ui::Event& event) override {
        const std::string_view phase = event.phase == ui::EventPhase::Capture  ? "capture"
                                       : event.phase == ui::EventPhase::Target ? "target"
                                                                               : "bubble";
        log_->push_back(std::to_string(id()) + ":" + std::string(phase));
    }

private:
    std::vector<std::string>* log_;
};

struct Route {
    std::vector<std::string> log;
    ui::Event event;
};

Route dispatch(bool bind) {
    Route route;
    auto root = std::make_unique<Recorder>(1, &route.log);
    auto target = std::make_unique<Recorder>(2, &route.log);
    Recorder& target_ref = *target;
    root->add_child(std::move(target));
    if (bind) {
        check(target_ref.bind_event(
                  ui::EventType::PointerUp,
                  [](void* context, const ui::Event&) {
                      static_cast<std::vector<std::string>*>(context)->push_back("binding");
                  },
                  &route.log),
              "the test binding installs");
    }
    route.event.type = ui::EventType::PointerUp;
    ui::dispatch_event_to(target_ref, route.event);
    return route;
}

void test_dispatch_contract() {
    const Route never_bound = dispatch(false);
    check(never_bound.log.size() == 3, "capture, target and bubble run for a binding-less node");
    if (never_bound.log.size() == 3) {
        check_eq(never_bound.log[0], "1:capture", "parent capture phase");
        check_eq(never_bound.log[1], "2:target", "target phase");
        check_eq(never_bound.log[2], "1:bubble", "parent bubble phase");
    }

    const Route bound = dispatch(true);
    check(bound.log.size() == 4, "the binding adds exactly one target-phase invocation");
    check(index_of(bound.log, "2:target") < index_of(bound.log, "binding"),
          "the binding runs after the node's own target listener");
    check(index_of(bound.log, "binding") < index_of(bound.log, "1:bubble"),
          "the binding runs before bubbling");
    check(!bound.event.handled, "a read-only binding cannot consume the event");

    // The route log is unchanged when bindings are cleared: the feature is dormant without one.
    const Route cleared = dispatch(false);
    check(cleared.log == never_bound.log, "the route log matches when no binding is installed");
}

// Issue #532: a binding sees x/y in the bound node's box space; a native listener keeps the scene
// position. The child is offset inside its parent, so scene and node-local differ.
void test_bindings_read_node_local_position() {
    ui::Node root(1);
    auto child = std::make_unique<ui::Node>(2);
    ui::Node& child_ref = *child;
    root.add_child(std::move(child));
    child_ref.set_bounds(tessera::rendering::rhi::Rect{100.0f, 50.0f, 200.0f, 20.0f});

    struct Seen {
        float x = -1.0f;
        float y = -1.0f;
        float width = -1.0f;
        float height = -1.0f;
        int calls = 0;
    } seen;
    check(child_ref.bind_event(
              ui::EventType::PointerMove,
              [](void* context, const ui::Event& event) {
                  auto* out = static_cast<Seen*>(context);
                  out->x = event.x;
                  out->y = event.y;
                  // The payload a generated handler reads (issue #1729).
                  const ui::PointerEventInfo info = ui::pointer_event_info(event);
                  out->width = info.width;
                  out->height = info.height;
                  ++out->calls;
              },
              &seen),
          "the position binding installs");

    ui::Event move;
    move.type = ui::EventType::PointerMove;
    move.x = 150.0f;
    move.y = 55.0f;
    ui::dispatch_event_to(child_ref, move);
    check(seen.calls == 1 && seen.x == 50.0f && seen.y == 5.0f,
          "the binding reads node-local x/y (150-100, 55-50)");
    check(move.x == 150.0f && move.y == 55.0f, "the dispatched event keeps scene coordinates");
    // Issue #1729: the binding copy carries the bound node's extent (200x20 at (100,50)), so
    // x/width is a fraction with no state round trip; the scene event itself stays extent-free.
    check(seen.width == 200.0f && seen.height == 20.0f,
          "the binding payload carries the bound node's extent");
    check(seen.x / seen.width == 0.25f && seen.y / seen.height == 0.25f,
          "the node-local position normalizes against the payload extent");
    check(move.box_width == 0.0f && move.box_height == 0.0f,
          "the dispatched scene event keeps no extent (native listeners are untouched)");

    // A drag past the box edge (pointer capture) maps outside [0, width]: the handler clamps.
    move.x = 500.0f;
    ui::dispatch_event_to(child_ref, move);
    check(seen.x == 400.0f, "a position past the right edge maps beyond the width");
    check(seen.width == 200.0f, "a captured drag still normalizes against the same extent");

    // A node that never had a layout reports a zero extent (the handler guards the division).
    ui::Node bare_root(5);
    auto bare = std::make_unique<ui::Node>(6);
    ui::Node& bare_ref = *bare;
    bare_root.add_child(std::move(bare));
    Seen bare_seen;
    check(bare_ref.bind_event(
              ui::EventType::PointerMove,
              [](void* context, const ui::Event& event) {
                  auto* out = static_cast<Seen*>(context);
                  out->width = ui::pointer_event_info(event).width;
              },
              &bare_seen),
          "the unlaid-out node's binding installs");
    ui::Event bare_move;
    bare_move.type = ui::EventType::PointerMove;
    bare_move.x = 3.0f;
    bare_move.y = 4.0f;
    ui::dispatch_event_to(bare_ref, bare_move);
    check(bare_seen.width == 0.0f, "a node without a layout reports a zero extent");

    // A non-pointer event is not remapped.
    ui::Node key_root(3);
    auto key_child = std::make_unique<ui::Node>(4);
    ui::Node& key_ref = *key_child;
    key_root.add_child(std::move(key_child));
    key_ref.set_bounds(tessera::rendering::rhi::Rect{10.0f, 10.0f, 5.0f, 5.0f});
    Seen key_seen;
    check(
        key_ref.bind_event(
            ui::EventType::KeyDown,
            [](void* context, const ui::Event& event) { static_cast<Seen*>(context)->x = event.x; },
            &key_seen),
        "the key binding installs");
    ui::Event key;
    key.type = ui::EventType::KeyDown;
    key.x = 12.0f;
    ui::dispatch_event_to(key_ref, key);
    check(key_seen.x == 12.0f, "a key event keeps its fields untouched");

    // PointerCancel (issue #1704) carries pointer position like every other pointer event: the
    // binding sees node-local coords past the edge (a cancelled drag outside the box) with the
    // bound node's extent, while the scene event keeps scene coords.
    Seen cancel_seen;
    check(child_ref.bind_event(
              ui::EventType::PointerCancel,
              [](void* context, const ui::Event& event) {
                  auto* out = static_cast<Seen*>(context);
                  out->x = event.x;
                  out->y = event.y;
                  const ui::PointerEventInfo info = ui::pointer_event_info(event);
                  out->width = info.width;
                  out->height = info.height;
                  ++out->calls;
              },
              &cancel_seen),
          "the cancel binding installs");
    ui::Event cancel;
    cancel.type = ui::EventType::PointerCancel;
    cancel.x = 90.0f; // left of the box at x=100
    cancel.y = 300.0f;
    ui::dispatch_event_to(child_ref, cancel);
    check(cancel_seen.calls == 1 && cancel_seen.x == -10.0f && cancel_seen.y == 250.0f,
          "the cancel binding reads node-local x/y, negative past the edge");
    check(cancel_seen.width == 200.0f && cancel_seen.height == 20.0f,
          "the cancel binding payload carries the bound node's extent");
    check(cancel.x == 90.0f && cancel.y == 300.0f, "the dispatched cancel keeps scene coordinates");
}

// A handler on a track or a handle hears a press on the child drawn inside it, in its own box
// space; the hover boundary events stay on their target.
void test_pointer_bindings_bubble() {
    ui::Node root(1);
    root.set_bounds(tessera::rendering::rhi::Rect{0.0f, 0.0f, 400.0f, 400.0f});
    auto child = std::make_unique<ui::Node>(2);
    ui::Node& child_ref = *child;
    root.add_child(std::move(child));
    child_ref.set_bounds(tessera::rendering::rhi::Rect{100.0f, 50.0f, 200.0f, 20.0f});
    auto grip = std::make_unique<ui::Node>(3);
    ui::Node& grip_ref = *grip;
    child_ref.add_child(std::move(grip));
    grip_ref.set_bounds(tessera::rendering::rhi::Rect{40.0f, 0.0f, 10.0f, 20.0f});

    struct Heard {
        int calls = 0;
        float x = 0.0f;
    } heard;
    const auto record = [](void* context, const ui::Event& event) {
        auto* out = static_cast<Heard*>(context);
        ++out->calls;
        out->x = event.x;
    };
    for (const ui::EventType type :
         {ui::EventType::PointerDown, ui::EventType::PointerMove, ui::EventType::PointerUp,
          ui::EventType::PointerCancel, ui::EventType::PointerEnter}) {
        check(child_ref.bind_event(type, record, &heard), "the ancestor binding installs");
        heard = Heard{};
        ui::Event event;
        event.type = type;
        event.x = 145.0f;
        event.y = 60.0f;
        ui::dispatch_event_to(grip_ref, event);
        if (type == ui::EventType::PointerEnter) {
            check(heard.calls == 0, "a boundary event stays on its target");
        } else {
            check(heard.calls == 1 && heard.x == 45.0f,
                  "a raw pointer event bubbles in the ancestor's box space");
        }
    }

    check(grip_ref.bind_event(
              ui::EventType::PointerDown,
              [](void*, const ui::Event& event) { event.stop_propagation(); }, nullptr),
          "the stopping binding installs");
    heard = Heard{};
    ui::Event down;
    down.type = ui::EventType::PointerDown;
    ui::dispatch_event_to(grip_ref, down);
    check(heard.calls == 0, "stop_propagation ends the walk");
}

} // namespace

int main() {
    test_pointer_bindings_bubble();
    test_bindings_read_node_local_position();
    test_payload_mapping();
    test_binding_capacity();
    test_dispatch_contract();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "scene event binding tests passed\n";
    return 0;
}
