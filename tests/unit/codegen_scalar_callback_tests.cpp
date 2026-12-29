// SPDX-License-Identifier: MIT

// #1069 end to end: a callee calls scalar callback props (`(value: int) => void`,
// `(r: float) => void`) with expressions, and the parent's typed arrows write its own state. The
// TSX is compiled through the real front end into generated C++ (`Stepper`, `Host`), then a click
// on the callee's Button reaches the parent. An unset callback is skipped.

#include "Cards.hpp"
#include "Host.hpp"
#include "Infer.hpp"
#include "Stepper.hpp"
#include "Wrap.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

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
            check(has_text(root, "id2@9"), "onPick's first two values reached the parent");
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
    // A caller-supplied std::function receives all the values of a several-parameter callback.
    {
        ui::Node root(5);
        scalar_callback::Stepper stepper;
        std::string seen;
        stepper.prop_onPick_ = [&seen](std::string_view id, int index, bool on) {
            seen = std::string(id) + " " + std::to_string(index) + (on ? " on" : " off");
        };
        stepper.build(root);
        if (ui::Node* button = find_kind(root, "Button")) {
            ui::Event click = click_event();
            ui::dispatch_event_to(*button, click);
        }
        check(seen == "id0 7 on", "three values arrive in order");
    }
    // Un-annotated parameters are typed by the prop, and a wrapper hands the callback on.
    {
        ui::Node root(6);
        scalar_callback::Infer infer;
        std::string forwarded;
        infer.prop_onPick_ = [&forwarded](std::string_view id, int index, bool) {
            forwarded = std::string(id) + " " + std::to_string(index);
        };
        infer.build(root);
        infer.apply_props();
        ui::Node* first = find_kind(root, "Button");
        check(first != nullptr, "the inferred caller's Button exists");
        if (first != nullptr) {
            ui::Event click = click_event();
            ui::dispatch_event_to(*first, click);
            infer.update();
            check(has_text(root, "id0/7/true"), "the inferred arrow read all three values");
            check(has_text(root, "count 2"), "the inferred int reached the state");
        }
        ui::Node* second = nullptr;
        std::vector<ui::Node*> pending{&root};
        while (!pending.empty()) {
            ui::Node* node = pending.back();
            pending.pop_back();
            if (node->element_kind() == "Button" && node != first) {
                second = node;
            }
            for (const auto& child : node->children()) {
                pending.push_back(child.get());
            }
        }
        check(second != nullptr, "the forwarding caller's Button exists");
        if (second != nullptr) {
            ui::Event click = click_event();
            ui::dispatch_event_to(*second, click);
        }
        check(forwarded == "id0 7", "a forwarded callback passes its values on");
    }
    // An omitted record prop is null; a default record is not.
    {
        ui::Node root(7);
        scalar_callback::Cards cards;
        cards.build(root);
        cards.apply_props();
        cards.update();
        check(has_text(root, "nobody"), "the card without a user shows the fallback");
        check(has_text(root, "ann"), "the card with a user shows the name");
        check(has_text(root, "present"), "`user !== null` holds for a passed record");
    }
    {
        ui::Node root(8);
        scalar_callback::Card card;
        card.prop_user_ = scalar_callback::gen::User{};
        card.build(root);
        check(!has_text(root, "nobody") && has_text(root, "present"),
              "a default record is not an omitted one");
    }
    if (failures == 0) {
        tessera::testing::out() << "codegen_scalar_callback: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
