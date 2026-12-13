// SPDX-License-Identifier: MIT

// #1728 end to end: a callee calls event-typed callback props (`(e: PointerEvent) => void`,
// `(e: KeyEvent) => void`) with its own handlers' payloads, and the parent's annotated arrows
// read the payload fields (`e.x`, `e.pointerId`, `e.button`, `e.ctrl`, `e.key`). The TSX is
// compiled through the real front end into generated C++ (`Pad`, `Host`), then a pointer move on
// the callee's Button reaches the parent with its pointer identity intact. An unset callback is
// skipped.

#include "Host.hpp"
#include "Pad.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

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

bool has_text(const ui::Node& node, std::string_view text) {
    const std::optional<ui::PaintData>& paint = node.paint_data();
    if (paint && paint->text == text) {
        return true;
    }
    for (const auto& child : node.children()) {
        if (has_text(*child, text)) {
            return true;
        }
    }
    return false;
}

ui::Node* find_kind(ui::Node& node, std::string_view kind) {
    if (node.element_kind() == kind) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_kind(*child, kind)) {
            return found;
        }
    }
    return nullptr;
}

// The callee's paint Button is the first Button; its key Button is the second.
ui::Node* find_buttons(ui::Node& node, std::vector<ui::Node*>& out) {
    if (node.element_kind() == "Button") {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        find_buttons(*child, out);
    }
    return nullptr;
}

ui::Event pointer_move_event() {
    ui::Event move;
    move.type = ui::EventType::PointerMove;
    move.x = 12.5f;
    move.y = 3.0f;
    move.pointer_id = 42;
    move.pointer_kind = ui::PointerKind::Touch;
    move.button = ui::PointerButton::Right;
    return move;
}

ui::Event key_event() {
    ui::Event key;
    key.type = ui::EventType::KeyDown;
    key.key = 'A';
    key.modifiers = ui::Modifier::Control;
    return key;
}

} // namespace

int main() {
    {
        ui::Node root(1);
        event_callback::Host host;
        host.build(root);
        host.apply_props();
        std::vector<ui::Node*> buttons;
        find_buttons(root, buttons);
        check(buttons.size() == 2, "the callee's two Buttons exist");
        if (buttons.size() == 2) {
            ui::Event move = pointer_move_event();
            ui::dispatch_event_to(*buttons[0], move);
            host.update();
            check(has_text(root, "12.5"), "onPaint(e) delivered e.x to the parent handler");
            check(has_text(root, "42"), "e.pointerId crossed the component boundary intact");
            check(has_text(root, "2"), "e.button is the schema code for Right");
            ui::Event key = key_event();
            ui::dispatch_event_to(*buttons[1], key);
            host.update();
            check(has_text(root, "7"), "e.ctrl and e.key read in the parent's key handler");
        }
    }
    // The callbacks are unset on a standalone callee: the events must not call an empty function.
    {
        ui::Node root(2);
        event_callback::Pad pad;
        pad.build(root);
        std::vector<ui::Node*> buttons;
        find_buttons(root, buttons);
        check(buttons.size() == 2, "a standalone callee's Buttons exist");
        if (buttons.size() == 2) {
            ui::Event move = pointer_move_event();
            ui::dispatch_event_to(*buttons[0], move);
            ui::Event key = key_event();
            ui::dispatch_event_to(*buttons[1], key);
            check(true, "an unset event callback is skipped");
        }
    }
    // A caller-supplied std::function receives the exact payload record.
    {
        ui::Node root(3);
        event_callback::Pad pad;
        ui::PointerEventInfo seen{};
        bool called = false;
        pad.prop_onPaint_ = [&seen, &called](const ui::PointerEventInfo& event) {
            seen = event;
            called = true;
        };
        pad.build(root);
        std::vector<ui::Node*> buttons;
        find_buttons(root, buttons);
        if (!buttons.empty()) {
            ui::Event move = pointer_move_event();
            ui::dispatch_event_to(*buttons[0], move);
        }
        check(called && seen.x == 12.5f && seen.pointer_id == 42 &&
                  seen.button == ui::PointerButton::Right &&
                  seen.pointer_kind == ui::PointerKind::Touch,
              "the callee passed its PointerEventInfo payload to the callback unchanged");
    }
    if (failures == 0) {
        tessera::testing::out() << "codegen_event_callback: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
