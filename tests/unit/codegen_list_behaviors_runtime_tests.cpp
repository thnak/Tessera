// SPDX-License-Identifier: MIT

// Issue #1174, per-item path: a keyed list of nested components that use `usePressFeedback`. The
// generated `LiveList` calls no behavior hook itself; its attach/refresh/detach_behaviors reach
// every per-item `Chip`, an item created after attach joins through the stored router, and the
// conditional (static) `Chip` forwards too. Each Chip paints its `pressed` output, so the scene
// shows which one the pointer is on. No GPU.

#include "tessera/testing/err_stream.hpp"
#include "Chip.hpp"
#include "LiveList.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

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

constexpr std::size_t kPresenceCount = 2;

ui::InputEvent pointer(ui::InputEventType type, float y) {
    ui::InputEvent event;
    event.type = type;
    event.x = 10;
    event.y = y;
    event.pointer_id = 1;
    event.pointer_kind = ui::PointerKind::Mouse;
    event.button = ui::PointerButton::Left;
    event.is_primary = true;
    return event;
}

// The Chip root's last child paints `pressed` (node::9 is appended after the label text and the
// list of notes, so it is the final child).
std::string pressed_text(const ui::Node& host) {
    if (host.children().empty()) {
        return "<none>";
    }
    const ui::Node& chip_root = *host.children().front();
    const auto& paint = chip_root.children().back()->paint_data();
    return paint.has_value() ? std::string(paint->text) : std::string("<unset>");
}

// Hosts stack at 40 px steps (bounds are parent-relative); every other node is empty so the hit is
// the Chip root view.
void lay_out(ui::Node& page_root, std::size_t hosts) {
    page_root.set_bounds({0, 0, 100, 400});
    for (std::size_t i = 0; i < page_root.children().size(); ++i) {
        ui::Node& child = *page_root.children()[i];
        if (i < kPresenceCount || i >= kPresenceCount + hosts) {
            child.set_bounds({0, 0, 0, 0});
            continue;
        }
        const float y = 40.0f * static_cast<float>(i - kPresenceCount);
        child.set_bounds({0, y, 100, 30});
        for (const auto& inner : child.children()) {
            inner->set_bounds({0, 0, 100, 30});
            for (const auto& leaf : inner->children()) {
                leaf->set_bounds({0, 0, 0, 0});
            }
        }
    }
}

} // namespace

int main() {
    ui::Node root{1000};
    livelist::LiveList page;
    page.build(root);
    page.mount();
    check(root.children().size() == 1, "the page built its root view");
    if (root.children().size() != 1) {
        return 1;
    }
    ui::Node& page_root = *root.children().front();

    // Attach before the keyed list is populated: every item below is created after attach, so it
    // must join through the router the page kept.
    ui::InputRouter router;
    ui::UpdateScheduler scheduler;
    page.attach_scheduler(scheduler);
    page.attach_behaviors(router);
    page.update();
    const std::size_t hosts = page_root.children().size() - kPresenceCount;
    check(hosts == 3, "three keyed Chip hosts are built");
    lay_out(page_root, hosts);
    check(pressed_text(*page_root.children()[kPresenceCount + 1]) == "false",
          "a fresh per-item Chip reports not pressed");

    router.dispatch(root, pointer(ui::InputEventType::PointerDown, 50.0f));
    page.refresh_behaviors();
    scheduler.flush();
    check(pressed_text(*page_root.children()[kPresenceCount]) == "false",
          "the first item is not pressed");
    check(pressed_text(*page_root.children()[kPresenceCount + 1]) == "true",
          "the pointer presses the second per-item Chip through the host");
    check(pressed_text(*page_root.children()[kPresenceCount + 2]) == "false",
          "the third item is not pressed");
    router.dispatch(root, pointer(ui::InputEventType::PointerUp, 50.0f));
    page.refresh_behaviors();
    scheduler.flush();
    check(pressed_text(*page_root.children()[kPresenceCount + 1]) == "false",
          "pointer up releases it");

    page.detach_behaviors();
    router.dispatch(root, pointer(ui::InputEventType::PointerDown, 50.0f));
    page.refresh_behaviors();
    scheduler.flush();
    check(pressed_text(*page_root.children()[kPresenceCount + 1]) == "false",
          "a detached per-item behavior stays inert");
    router.dispatch(root, pointer(ui::InputEventType::PointerUp, 50.0f));

    page.detach_scheduler(scheduler);
    page.unmount();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
