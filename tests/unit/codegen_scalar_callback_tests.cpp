// SPDX-License-Identifier: MIT

// #1069 end to end: a callee calls scalar callback props (`(value: int) => void`,
// `(r: float) => void`) with expressions, and the parent's typed arrows write its own state. The
// TSX is compiled through the real front end into generated C++ (`Stepper`, `Host`), then a click
// on the callee's Button reaches the parent. An unset callback is skipped.

#include "Host.hpp"
#include "Stepper.hpp"
#include "Wrap.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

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

ui::Event click_event() {
    ui::Event click;
    click.type = ui::EventType::Click;
    click.x = 4.0f;
    click.y = 4.0f;
    click.pointer_kind = ui::PointerKind::Mouse;
    click.button = ui::PointerButton::Left;
    return click;
}

} // namespace

int main() {
    {
        ui::Node root(1);
        scalar_callback::Host host;
        host.build(root);
        host.apply_props();
        check(has_text(root, "lo"), "the float state starts below the threshold");
        check(has_text(root, "none"), "the string state starts at its initial value");
        ui::Node* button = find_kind(root, "Button");
        check(button != nullptr, "the callee's Button exists");
        if (button != nullptr) {
            ui::Event click = click_event();
            ui::dispatch_event_to(*button, click);
            host.update();
            check(has_text(root, "4"), "onChange(clamp(value + 2, 0, 9)) wrote the parent's int");
            check(has_text(root, "hi"),
                  "onRatio(value) widened the int into the parent's float state");
            check(has_text(root, "n2"), "onName copied the string into the parent's state");
        }
    }
    // The callbacks are unset on a standalone callee: the click must not call an empty function.
    {
        ui::Node root(2);
        scalar_callback::Stepper stepper;
        stepper.build(root);
        ui::Node* button = find_kind(root, "Button");
        check(button != nullptr, "a standalone Button exists");
        if (button != nullptr) {
            ui::Event click = click_event();
            ui::dispatch_event_to(*button, click);
            check(true, "an unset scalar callback is skipped");
        }
    }
    // A caller-supplied std::function receives the exact scalar.
    {
        ui::Node root(3);
        scalar_callback::Stepper stepper;
        int seen = -1;
        stepper.prop_onChange_ = [&seen](int value) { seen = value; };
        stepper.build(root);
        ui::Node* button = find_kind(root, "Button");
        if (button != nullptr) {
            ui::Event click = click_event();
            ui::dispatch_event_to(*button, click);
        }
        check(seen == 2, "the callee passed value + 2 (value defaults to 0) as an int");
    }
    // A wrapper hands its own string callback on to the callee.
    {
        ui::Node root(4);
        scalar_callback::Wrap wrap;
        std::string seen;
        wrap.prop_onName_ = [&seen](std::string_view name) { seen = name; };
        wrap.build(root);
        ui::Node* button = find_kind(root, "Button");
        check(button != nullptr, "the wrapped Button exists");
        if (button != nullptr) {
            ui::Event click = click_event();
            ui::dispatch_event_to(*button, click);
        }
        check(seen == "n0", "the wrapper's caller received the callee's string");
        wrap.update();
        check(has_text(root, "pings 1"), "a handler that takes no argument still runs");
    }
    if (failures == 0) {
        tessera::testing::out() << "codegen_scalar_callback: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
