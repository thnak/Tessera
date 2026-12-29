// SPDX-License-Identifier: MIT

// Issue #1612 end to end: a provider carries a declared handler through a static context, and a
// consumer's click calls it through the provider's generated base. Both the direct-handler form
// and the record-valued context form are compiled from the TSX fixture and exercised.

#include "BoxPage.hpp"
#include "MappedDirect.hpp"
#include "MappedLinks.hpp"
#include "MappedPage.hpp"
#include "NavHost.hpp"
#include "NavLayout.hpp"
#include "RecordHost.hpp"
#include "SlotHost.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <optional>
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
        context_handler::NavHost host;
        host.prop_href_ = "/home";
        host.build(root);
        host.apply_props();
        ui::Node* button = find_kind(root, "Button");
        check(button != nullptr, "the direct handler consumer's Button exists");
        if (button != nullptr) {
            ui::Event click = click_event();
            ui::dispatch_event_to(*button, click);
            host.update();
            check(has_text(root, "/home"),
                  "the consumer's context call reached the provider's declared handler");
        }
    }
    {
        ui::Node root(2);
        context_handler::RecordHost host;
        host.prop_href_ = "/detail";
        host.build(root);
        host.apply_props();
        check(has_text(root, "route"), "the record context's data field reached the consumer");
        ui::Node* button = find_kind(root, "Button");
        check(button != nullptr, "the record handler consumer's Button exists");
        if (button != nullptr) {
            ui::Event click = click_event();
            ui::dispatch_event_to(*button, click);
            host.update();
            check(has_text(root, "/detail"),
                  "the record handler field call reached the provider's declared handler");
        }
    }
    {
        ui::Node root(3);
        context_handler::SlotHost host;
        host.prop_href_ = "/slot";
        host.build(root);
        host.apply_props();
        ui::Node* button = find_kind(root, "Button");
        check(button != nullptr, "the slot-provided consumer's Button exists");
        if (button != nullptr) {
            ui::Event click = click_event();
            ui::dispatch_event_to(*button, click);
            host.update();
            host.child_1().update();
            check(has_text(root, "/slot"),
                  "a provider wrapping its own slot reaches the caller-owned consumer");
        }
    }
    {
        // A consumer in slot content shows the provided value after the first frame: the value
        // arrives during build(), before a scheduler is attached.
        ui::Node root(4);
        ui::UpdateScheduler scheduler;
        context_handler::BoxPage page;
        page.prop_tone_ = "dark";
        page.build(root);
        page.attach_scheduler(scheduler);
        page.mount();
        (void)scheduler.flush();
        check(has_text(root, "slot:dark"), "a slot consumer shows the provided value");
        page.detach_scheduler(scheduler);
    }
    {
        // Consumers made by .map, at first render, on a later item and on a value change.
        ui::Node root(5);
        ui::UpdateScheduler scheduler;
        context_handler::MappedPage page;
        page.prop_tone_ = "dark";
        page.build(root);
        page.attach_scheduler(scheduler);
        page.mount();
        (void)scheduler.flush();
        check(has_text(root, "a:dark") && has_text(root, "b:dark"),
              "mapped slot consumers show the provided value");
        page.set_rows({"a", "c"});
        (void)scheduler.flush();
        check(has_text(root, "c:dark"), "a later mapped consumer shows the provided value");
        page.prop_tone_ = "light";
        page.update();
        (void)scheduler.flush();
        check(has_text(root, "a:light") && has_text(root, "c:light"),
              "a value change reaches the mapped consumers");
        page.set_rows({"a", "b"});
        (void)scheduler.flush();
        check(has_text(root, "b:light"), "a revived mapped consumer shows the current value");
        page.detach_scheduler(scheduler);
    }
    {
        ui::Node root(6);
        ui::UpdateScheduler scheduler;
        context_handler::MappedDirect page;
        page.prop_tone_ = "dark";
        page.build(root);
        page.attach_scheduler(scheduler);
        page.mount();
        (void)scheduler.flush();
        check(has_text(root, "d:dark"), "a mapped consumer under its own provider sees the value");
        page.set_rows({"d", "e"});
        (void)scheduler.flush();
        check(has_text(root, "e:dark"), "a later one does too");
        page.detach_scheduler(scheduler);
    }
    {
        ui::Node root(7);
        ui::UpdateScheduler scheduler;
        context_handler::MappedLinks page;
        page.build(root);
        page.attach_scheduler(scheduler);
        page.mount();
        (void)scheduler.flush();
        ui::Node* button = find_kind(root, "Button");
        check(button != nullptr, "the mapped handler consumer's Button exists");
        if (button != nullptr) {
            ui::Event click = click_event();
            ui::dispatch_event_to(*button, click);
            (void)scheduler.flush();
            check(has_text(root, "/mapped"), "a mapped link reaches the provider's handler");
        }
        page.detach_scheduler(scheduler);
    }
    if (failures == 0) {
        tessera::testing::out() << "codegen_context_handler: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
