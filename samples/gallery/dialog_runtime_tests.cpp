// SPDX-License-Identifier: MIT

// Headless runtime test of the `<dialog>` HTML tag lowering (issue #1052, ADR-059 group E,
// ADR-081): the generated `DialogPage` lowers `<dialog open aria-label onClose>` onto the library
// `Dialog` in the modal layer over the window's OverlayHost. Keyboard and pointer input go through
// the real InputRouter and the overlay input filter, so the host's focus trap, Escape dismissal,
// focus restore and outside-press rule are the real ones. No GPU.

#include "page_table.hpp"
#include "resources.hpp"
#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/overlay/overlay.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;
namespace key = tessera::ui::key;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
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

bool has_class(const ui::Node& node, std::string_view name) {
    std::string_view rest = node.class_name();
    while (!rest.empty()) {
        const std::size_t end = rest.find(' ');
        if (rest.substr(0, end) == name) {
            return true;
        }
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
    }
    return false;
}

bool is_within(const ui::Node* node, const ui::Node* ancestor) {
    for (; node != nullptr; node = node->parent()) {
        if (node == ancestor) {
            return true;
        }
    }
    return false;
}

class Fixture {
public:
    Fixture() {
        resources_ = gallery::load_resources();
        if (!resources_) {
            return;
        }
        gallery::Args args;
        scene_.root.set_class_name(gallery::root_classes(args));
        tessera::app::HostConfig config;
        config.width = 800.0f;
        config.height = 640.0f;
        host_ = std::make_unique<tessera::app::AppHost>(
            scene_.root, gallery::make_sheet(*resources_), loop_, config);
        host_->register_embedded_theme(resources_->theme_blob);
        if (!host_->set_theme(args.theme)) {
            host_.reset();
            return;
        }
        host_->set_update_scheduler(&scene_.scheduler);
        host_->attach_input_router(pump_.router());
        pump_.set_input_filter(
            [](void* user, ui::Node&, const ui::InputEvent& event) {
                return static_cast<tessera::app::AppHost*>(user)->handle_overlay_input(event);
            },
            host_.get());
        scene_.mount_overlays(host_->overlays());
        frame(0.0);
        frame(0.0);
    }

    ~Fixture() {
        scene_.unmount_overlays();
    }
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;

    [[nodiscard]] bool ok() const {
        return host_ != nullptr;
    }
    [[nodiscard]] gallery::DialogPage& page() {
        return scene_.page;
    }
    [[nodiscard]] ui::Node& root() {
        return scene_.root;
    }
    [[nodiscard]] std::size_t open_in(ui::OverlayLayer which) {
        return host_->overlays().size(which);
    }
    [[nodiscard]] ui::Node* layer(ui::OverlayLayer which) {
        return host_->overlays().layer_node(which);
    }

    void frame(double dt) {
        now_ += dt;
        clock_.advance(dt);
        ui::FocusManager& focus = pump_.router().focus_manager();
        focus.set_root(scene_.root);
        focus.sync_focus_trap(scene_.root);
        (void)host_->begin_frame(dt, 1.0);
        host_->end_frame();
    }

    void pump() {
        (void)pump_.pump(scene_.root, loop_);
        frame(0.0);
        frame(0.0);
        frame(0.0);
    }

    ui::InputEvent pointer(ui::InputEventType type, float x, float y) const {
        ui::InputEvent event;
        event.type = type;
        event.x = x;
        event.y = y;
        event.pointer_id = 0;
        event.pointer_kind = ui::PointerKind::Mouse;
        event.button = type == ui::InputEventType::PointerMove ? ui::PointerButton::None
                                                               : ui::PointerButton::Left;
        event.is_primary = true;
        event.timestamp_s = now_;
        return event;
    }

    void key(ui::KeyCode code, ui::Modifier modifiers = ui::Modifier::None) {
        ui::InputEvent down;
        down.type = ui::InputEventType::KeyDown;
        down.key = code;
        down.modifiers = modifiers;
        down.timestamp_s = now_;
        ui::InputEvent up = down;
        up.type = ui::InputEventType::KeyUp;
        (void)pump_.queue().push(down);
        (void)pump_.queue().push(up);
        pump();
    }

    void back() {
        ui::InputEvent event;
        event.type = ui::InputEventType::BackRequested;
        event.timestamp_s = now_;
        (void)pump_.queue().push(event);
        pump();
    }

    void press_at(float x, float y) {
        (void)pump_.queue().push(pointer(ui::InputEventType::PointerMove, x, y));
        (void)pump_.queue().push(pointer(ui::InputEventType::PointerDown, x, y));
        (void)pump_.queue().push(pointer(ui::InputEventType::PointerUp, x, y));
        pump();
    }

    void click(ui::Node& node) {
        const tessera::rendering::rhi::Rect box = node.world_bounds();
        press_at(box.x + box.width * 0.5f, box.y + box.height * 0.5f);
    }

    void focus(ui::Node& node) {
        pump_.router().focus_manager().request_focus(&node);
        frame(0.0);
    }

    [[nodiscard]] ui::Node* focused() {
        return pump_.router().focus_manager().focused();
    }

    [[nodiscard]] ui::Node* find(const std::function<bool(const ui::Node&)>& predicate,
                                 ui::Node* within = nullptr) {
        ui::Node* found = nullptr;
        std::function<void(ui::Node&)> walk = [&](ui::Node& node) {
            if (found != nullptr) {
                return;
            }
            if (predicate(node)) {
                found = &node;
                return;
            }
            for (const auto& child : node.children()) {
                walk(*child);
            }
        };
        walk(within != nullptr ? *within : scene_.root);
        return found;
    }

    [[nodiscard]] ui::Node* by_role(std::string_view role, std::string_view label,
                                    ui::Node* within = nullptr) {
        return find(
            [&](const ui::Node& node) {
                return node.role() == role && aria(node, "aria-label") == label;
            },
            within);
    }

private:
    std::optional<gallery::Resources> resources_;
    gallery::Scene<gallery::DialogPage> scene_;
    tessera::runtime::ManualClock clock_;
    tessera::runtime::RuntimeLoop loop_{clock_};
    std::unique_ptr<tessera::app::AppHost> host_;
    ui::InputPump pump_;
    double now_ = 0.0;
};

void test_dialog_tag() {
    Fixture f;
    check(f.ok(), "dialog tag: the fixture builds");
    if (!f.ok()) {
        return;
    }
    constexpr ui::OverlayLayer kModal = ui::OverlayLayer::Modal;
    check(!f.page().dialogOpen(), "dialog tag: starts closed");
    check(f.open_in(kModal) == 0, "dialog tag closed: no modal-layer entry");
    check(f.by_role("region", "Delete project?") == nullptr,
          "dialog tag closed: no region in the tree");
    ui::Node* opener = f.by_role("button", "Delete project");
    check(opener != nullptr, "dialog tag: the opener exists");
    if (opener == nullptr) {
        return;
    }
    check(has_class(*opener, "dialog-open"), "dialog tag: the opener carries its class");

    // Keyboard open moves focus into the modal layer; the trap keeps Tab and Shift+Tab inside.
    f.focus(*opener);
    f.key(key::kEnter);
    check(f.page().dialogOpen(), "dialog tag: Enter on the opener sets open");
    check(f.open_in(kModal) == 1, "dialog tag open: one modal-layer entry");
    ui::Node* layer = f.layer(kModal);
    ui::Node* region = layer != nullptr ? f.by_role("region", "Delete project?", layer) : nullptr;
    check(region != nullptr, "dialog tag open: a region named by the title in the modal layer");
    if (region == nullptr) {
        return;
    }
    check(has_class(*region, "tdlg-md"), "dialog tag: the default size class is tdlg-md");
    const ui::Node* heading =
        f.find([](const ui::Node& n) { return n.role() == "heading"; }, region);
    check(heading != nullptr && aria(*heading, "aria-level") == "2",
          "dialog tag: a level 2 heading");
    ui::Node* close = f.by_role("button", "Close", layer);
    check(close != nullptr, "dialog tag: the library Close control exists");
    check(is_within(f.focused(), layer), "dialog tag: focus moved inside on open");
    for (int i = 0; i < 6; ++i) {
        f.key(key::kTab);
        check(is_within(f.focused(), layer), "dialog tag: Tab stays inside the dialog");
    }
    f.key(key::kTab, ui::Modifier::Shift);
    check(is_within(f.focused(), layer), "dialog tag: Shift+Tab stays inside the dialog");

    // Escape dismisses through the overlay host; onClose clears the controlled state and focus
    // returns to the opener.
    f.key(key::kEscape);
    check(!f.page().dialogOpen(), "dialog tag: Escape runs onClose, which clears open");
    check(f.open_in(kModal) == 0, "dialog tag: the entry closes after Escape");
    check(f.focused() == opener, "dialog tag: focus returns to the opener on close");

    // Keyboard reopen: an outside press does not dismiss a modal, Back dismisses like Escape and
    // returns focus to the opener.
    f.key(key::kEnter);
    check(f.page().dialogOpen() && f.open_in(kModal) == 1, "dialog tag: reopens from keyboard");
    f.press_at(790.0f, 630.0f);
    check(f.page().dialogOpen() && f.open_in(kModal) == 1,
          "dialog tag: a press outside does not dismiss the modal dialog");
    f.back();
    check(!f.page().dialogOpen() && f.open_in(kModal) == 0,
          "dialog tag: Back runs onClose and closes");
    check(f.focused() == opener, "dialog tag: focus returns to the opener on Back");

    // Pointer open and the Close control close through onClose.
    f.click(*opener);
    check(f.page().dialogOpen() && f.open_in(kModal) == 1,
          "dialog tag: a pointer press on the opener opens it");
    layer = f.layer(kModal);
    close = layer != nullptr ? f.by_role("button", "Close", layer) : nullptr;
    check(close != nullptr, "dialog tag: Close exists on reopen");
    if (close == nullptr) {
        return;
    }
    f.click(*close);
    check(!f.page().dialogOpen() && f.open_in(kModal) == 0,
          "dialog tag: the Close control runs onClose and closes");
}

} // namespace

int main() {
    test_dialog_tag();
    if (failures != 0) {
        std::cerr << "gallery_dialog_runtime: " << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "gallery_dialog_runtime: ok\n";
    return 0;
}
