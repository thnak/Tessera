// SPDX-License-Identifier: MIT
//
// `BottomSheetSwitcher` end to end (docs/specs/components/BottomSheetSwitcher.md FR3, AR2): the
// generated `BottomSheetSwitcherPage` (golden C++ from packages/tessera-ui/BottomSheetSwitcher.tsx,
// ADR-040) mounts over a `TestApp` with the window's `OverlayHost`, and the focus, dismissal and
// announcement contracts run through the real frame pipeline. No GPU, no wall clock. The swap is
// driven through the page's own state setter, as a caller drives it: the next-step button sits
// under the modal scrim while the sheet is open.

#include "BottomSheetSwitcherPage.hpp"
#include "tessera/appfw/overlay_service.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/accessibility/announcement_queue.hpp"
#include "tessera/ui/accessibility/live_regions.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/overlay/overlay.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_BOTTOMSHEET_CSS
#error "TESSERA_BOTTOMSHEET_CSS must be defined by the build"
#endif

namespace {

namespace ui = tessera::ui;
namespace key = tessera::ui::key;

int failures = 0;

void check(bool condition, std::string_view message) {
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

bool has_class(const ui::Node& node, std::string_view token) {
    const std::string classes = " " + std::string(node.class_name()) + " ";
    return classes.find(" " + std::string(token) + " ") != std::string::npos;
}

bool is_within(const ui::Node* node, const ui::Node* ancestor) {
    for (; node != nullptr; node = node->parent()) {
        if (node == ancestor) {
            return true;
        }
    }
    return false;
}

void collect(const ui::Node& node, const std::function<bool(const ui::Node&)>& predicate,
             std::vector<ui::Node*>& out) {
    if (predicate(node)) {
        out.push_back(const_cast<ui::Node*>(&node));
    }
    for (const auto& child : node.children()) {
        collect(*child, predicate, out);
    }
}

std::vector<ui::Node*> find_all(tessera::testing::TestApp& app,
                                const std::function<bool(const ui::Node&)>& predicate) {
    std::vector<ui::Node*> out;
    collect(app.root(), predicate, out);
    return out;
}

ui::Node* by_label(tessera::testing::TestApp& app, std::string_view label) {
    auto found = find_all(app, [label](const ui::Node& node) {
        return node.role() == "button" && aria(node, "aria-label") == label;
    });
    return found.empty() ? nullptr : found.front();
}

ui::Node* by_class(tessera::testing::TestApp& app, std::string_view token) {
    auto found = find_all(app, [token](const ui::Node& node) { return has_class(node, token); });
    return found.empty() ? nullptr : found.front();
}

ui::InputEvent keyboard(ui::InputEventType type, ui::KeyCode code) {
    ui::InputEvent event;
    event.type = type;
    event.key = code;
    return event;
}

// TestApp's scheduler flush and the overlay flush land across frames, so a gesture settles with
// `settle()` (the loop ticks the scheduler) and then forced frames flush the recorded overlay
// edge, the focus drain and the modal trap sync the window driver runs per frame.
void sync_trap(tessera::testing::TestApp& app) {
    ui::FocusManager& focus = app.pump().router().focus_manager();
    focus.set_root(app.root());
    focus.sync_focus_trap(app.root());
}

void settle_app(tessera::testing::TestApp& app) {
    // `settle()`'s steps run frames only when due, so a scheduler-only change may never paint;
    // the forced frames below run the pipeline tick (scheduler flush) and the overlay flush.
    (void)app.settle();
    app.settle_frame();
    (void)app.pump_once();
    app.settle_frame();
    sync_trap(app);
    app.settle_frame();
    sync_trap(app);
}

void press_key(tessera::testing::TestApp& app, ui::KeyCode code) {
    app.send(keyboard(ui::InputEventType::KeyDown, code));
    app.send(keyboard(ui::InputEventType::KeyUp, code));
    settle_app(app);
}

// The a11y StyleProvider over the host's computed styles (the window driver's adapter shape).
class HostStyles final : public ui::a11y::StyleProvider {
public:
    explicit HostStyles(ui::paint::StyleProvider& styles)
        : styles_(styles) {}

    [[nodiscard]] ui::style::ComputedStyle compute(const ui::Node& node) override {
        return styles_.compute(node);
    }

private:
    ui::paint::StyleProvider& styles_;
};

// One window around the generated page: the overlay host service over the app's own overlays, the
// sheet CSS, and the builders the page's own buttons drive.
struct Fixture {
    Fixture()
        : app(config()) {
        // The overlay service over the app's host: the same wiring `Scene::mount_overlays` gives a
        // gallery page, so the page's bindings open on the window's OverlayHost.
        overlay_service_.emplace(app.host().overlays());
        (void)app.provide<tessera::appfw::OverlayService>(*overlay_service_);
        (void)app.prepare();
        app.host().attach_input_router(app.pump().router());
        // TestApp's mount attaches behaviors through the page's forwarding, which lends the
        // child switcher its focus manager (the `focusFirst()` descent acts through it).
        app.mount(page, *app.services());
        app.settle_frame();
        app.settle_frame();
    }

    ~Fixture() {
        page.unmount();
    }

    static tessera::testing::TestApp::Config config() {
        tessera::testing::TestApp::Config config;
        config.width = 400.0f;
        config.height = 800.0f;
        std::ifstream sheet(TESSERA_BOTTOMSHEET_CSS, std::ios::binary);
        const std::string css((std::istreambuf_iterator<char>(sheet)),
                              std::istreambuf_iterator<char>());
        config.stylesheet = css + "\n.tbsh-root { display: flex; }\n"
                                  ".tbsw { display: flex; }\n"
                                  ".tbsh-content { display: flex; flex-direction: column; }\n";
        return config;
    }

    [[nodiscard]] ui::Node* focused() {
        return app.pump().router().focus_manager().focused();
    }

    [[nodiscard]] std::size_t modal_open() {
        return app.host().overlays().size(ui::OverlayLayer::Modal);
    }

    // The live-region contract (AR2): the panel host is a polite live region in the snapshot, and
    // the swap's rename of it queues exactly one polite announcement naming the new panel.
    void check_announcement(std::string_view expected_name) {
        HostStyles styles(app.host().styles());
        ui::a11y::A11ySnapshot next;
        (void)ui::a11y::build_a11y_tree(app.root(), styles, next);
        bool live_polite = false;
        for (const ui::a11y::A11yNode& node : next.nodes) {
            if (node.live == ui::a11y::Live::Polite && ui::a11y::name_of(node) == expected_name) {
                live_polite = true;
            }
        }
        check(live_polite,
              "AR2: the panel host is a polite live region named by the new panelLabel");
        const std::size_t queued = ui::a11y::collect_live_announcements(previous_, next, queue_);
        check(queued == 1, "AR2: the swap queues exactly one announcement");
        ui::accessibility::Announcement announced;
        check(queue_.take_next(announced) && announced.text == expected_name &&
                  announced.channel == ui::accessibility::LiveChannel::Polite,
              "AR2: the announcement is the new panel name, politely");
        check(queue_.empty(), "AR2: no further announcement is queued");
        previous_ = std::move(next);
    }

    tessera::testing::TestApp app;
    bottomsheet_switcher_demo::BottomSheetSwitcherPage page;
    std::optional<tessera::appfw::HostOverlayService> overlay_service_;
    ui::a11y::A11ySnapshot previous_;
    ui::accessibility::AnnouncementQueue queue_;
};

} // namespace

int main() {
    Fixture f;
    ui::Node* opener = by_label(f.app, "Open sheet");
    ui::Node* next = by_label(f.app, "Next panel");
    check(opener != nullptr && next != nullptr, "the page's opener and next buttons exist");
    check(f.modal_open() == 0, "closed: no entry in the modal layer");
    if (opener == nullptr || next == nullptr) {
        return 1;
    }

    // Open from keyboard focus: a pointer press on this button's label focuses nothing (the
    // gallery dialog test pins the same engine behaviour), so the modal trap would save no
    // opener to restore on close. With the opener focused, Enter opens it and the trap saves it.
    f.app.pump().router().focus_manager().request_focus(opener);
    press_key(f.app, key::kEnter);
    check(f.page.open(), "the opener sets open");
    check(f.modal_open() == 1, "open: one modal-layer entry");
    ui::Node* layer = f.app.host().overlays().layer_node(ui::OverlayLayer::Modal);
    ui::Node* pick = by_label(f.app, "Pick one");
    ui::Node* confirm = by_label(f.app, "Confirm one");
    ui::Node* handle = by_label(f.app, "Close sheet");
    ui::Node* panel_host = by_class(f.app, "tbsw-panel");
    check(pick != nullptr && handle != nullptr && panel_host != nullptr,
          "panel 1 shows with its button, the handle and the panel host");
    if (pick == nullptr || handle == nullptr || panel_host == nullptr) {
        return 1;
    }
    check(aria(*panel_host, "aria-live") == "polite",
          "the panel host is a polite live region (AR2)");
    check(f.focused() != nullptr && is_within(f.focused(), layer) && f.focused() != pick,
          "open: focus is inside the sheet, not on a panel button");
    check(is_within(pick, panel_host), "panel 1's button is attached under the panel host");

    // Seed the a11y snapshot the announcement diffs against, then swap to panel 2 while open.
    {
        HostStyles styles(f.app.host().styles());
        (void)ui::a11y::build_a11y_tree(f.app.root(), styles, f.previous_);
        ui::accessibility::AnnouncementQueue drained;
        (void)ui::a11y::collect_live_announcements({}, f.previous_, drained);
        check(drained.empty(), "the first snapshot announces nothing");
    }
    // The swap goes through the page's own state setter, as a caller drives it (the next-step
    // button sits under the modal scrim now): the scheduler flush runs the child effect, whose
    // descent stays pending until the frames below attach panel 2.
    f.page.set_step(2);
    settle_app(f.app);
    check(f.page.open() && f.page.step() == 2, "the swap sets step without closing");
    check(f.modal_open() == 1, "FR1: still one entry after the swap");
    pick = by_label(f.app, "Pick one");
    confirm = by_label(f.app, "Confirm one");
    panel_host = by_class(f.app, "tbsw-panel");
    check(confirm != nullptr && is_within(confirm, panel_host),
          "panel 2's button is attached under the panel host");
    check(f.focused() != nullptr && aria(*f.focused(), "aria-label") == "Confirm one" &&
              is_within(f.focused(), panel_host),
          "FR3: the swap moves focus into the new panel's first focusable (focused=" +
              std::string(f.focused() != nullptr ? aria(*f.focused(), "aria-label") : "<none>") +
              ")");
    check(f.page.open(), "FR3: the swap does not run onClose");

    // AR2: the swap renamed the polite live region; the collector queues its new name once.
    f.check_announcement("Confirm the plan");

    // A same-index re-render must not move focus or re-announce.
    press_key(f.app, key::kTab);
    ui::Node* before = f.focused();
    check(before != nullptr && is_within(before, layer), "Tab stays inside the sheet");
    f.page.set_step(2);
    settle_app(f.app);
    check(f.focused() == before, "a swap to the same index leaves focus alone");
    {
        HostStyles styles(f.app.host().styles());
        ui::a11y::A11ySnapshot same;
        (void)ui::a11y::build_a11y_tree(f.app.root(), styles, same);
        check(ui::a11y::collect_live_announcements(f.previous_, same, f.queue_) == 0 &&
                  f.queue_.empty(),
              "a swap to the same index announces nothing");
        f.previous_ = std::move(same);
    }

    // Out-of-range active shows panel 1 without crashing (ORD1), focus included.
    f.page.set_step(9);
    settle_app(f.app);
    check(f.page.open() && f.modal_open() == 1, "an out-of-range active keeps the sheet open");
    pick = by_label(f.app, "Pick one");
    check(pick != nullptr && is_within(pick, by_class(f.app, "tbsw-panel")),
          "ORD1: an out-of-range active shows the first panel");
    check(f.focused() != nullptr && aria(*f.focused(), "aria-label") == "Pick one",
          "ORD1: focus follows the clamped panel (focused=" +
              std::string(f.focused() != nullptr ? aria(*f.focused(), "aria-label") : "<none>") +
              ")");

    // Close by Escape: the sheet closes and focus returns to the opener the modal trap saved.
    press_key(f.app, key::kEscape);
    check(f.modal_open() == 0, "Escape closes the sheet");
    check(!f.page.open(), "Escape reaches onClose, which closes");
    settle_app(f.app);
    check(f.focused() != nullptr && aria(*f.focused(), "aria-label") == "Open sheet",
          "close returns focus to the opener (focused=" +
              std::string(f.focused() != nullptr ? aria(*f.focused(), "aria-label") : "<none>") +
              ")");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "library_bottomsheet_switcher_runtime: ok\n";
    return 0;
}
