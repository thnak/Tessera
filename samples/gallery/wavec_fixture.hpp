// SPDX-License-Identifier: MIT
//
// The fixture of the wave C runtime tests: the generated `WaveCPage` in the gallery's own `Scene`,
// the window's AppHost over the real gallery stylesheets and theme (so overlay placement and the
// toast's CSS timer are the real ones), an InputPump with the overlay filter the window installs,
// the behavior binding that makes the library Buttons live, and a manual clock. No GPU.
#pragma once

#include "page_table.hpp"
#include "resources.hpp"
#include "tessera/app/behavior_binding.hpp"
#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/overlay/overlay.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wavec {

namespace ui = tessera::ui;

extern int failures;

void check(bool condition, const std::string& message);

// The value of an aria attribute, or "<absent>".
[[nodiscard]] std::string aria(const ui::Node& node, std::string_view name);
// Whether `name` is one of the space-separated classes of the node.
[[nodiscard]] bool has_class(const ui::Node& node, std::string_view name);
// Whether `node` is `ancestor` or lies under it.
[[nodiscard]] bool is_within(const ui::Node* node, const ui::Node* ancestor);

// The host shape `HostBehaviorBinding` needs, over the fixture's pump.
class BehaviorHost {
public:
    explicit BehaviorHost(ui::InputPump& pump)
        : pump_(pump) {}
    [[nodiscard]] ui::InputRouter& input_router() {
        return pump_.router();
    }
    void set_input_hook(ui::InputPump::PostDispatchHook hook, void* user) {
        pump_.set_post_dispatch(hook, user);
    }
    void set_frame_tick_hook(void (*hook)(void*, double), void* user) {
        tick_ = hook;
        tick_user_ = user;
    }
    void tick(double now_s) const {
        if (tick_ != nullptr) {
            tick_(tick_user_, now_s);
        }
    }

private:
    ui::InputPump& pump_;
    void (*tick_)(void*, double) = nullptr;
    void* tick_user_ = nullptr;
};

class Fixture {
public:
    Fixture();
    ~Fixture();
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;

    [[nodiscard]] bool ok() const {
        return host_ != nullptr;
    }
    [[nodiscard]] gallery::WaveCPage& page() {
        return scene_.page;
    }
    [[nodiscard]] ui::Node& root() {
        return scene_.root;
    }
    [[nodiscard]] ui::OverlayHost& overlays() {
        return host_->overlays();
    }
    [[nodiscard]] ui::Node* layer(ui::OverlayLayer which) {
        return overlays().layer_node(which);
    }
    [[nodiscard]] std::size_t open_in(ui::OverlayLayer which) {
        return overlays().size(which);
    }
    [[nodiscard]] double now() const {
        return now_;
    }

    // One frame of `dt` seconds: the behavior tick, then the host frame (scheduler flush, overlay
    // flush, style, layout, placement, animation tick).
    void frame(double dt = 1.0 / 60.0);
    // `seconds` of frames at 60 Hz.
    void advance(double seconds);

    // Input through the pump, so the overlay filter, the router and the behaviors all see it.
    void key(ui::KeyCode code, ui::Modifier modifiers = ui::Modifier::None);
    void text(std::uint32_t codepoint);
    // Committed multi-codepoint text for the focused text field.
    void edit_text(std::string_view committed);
    void press_at(float x, float y);
    void click(ui::Node& node);
    void click_at(float x, float y);
    void hover(ui::Node& node);
    void hover_at(float x, float y);

    [[nodiscard]] ui::Node* focused();
    void focus(ui::Node& node);

    [[nodiscard]] ui::Node* find(const std::function<bool(const ui::Node&)>& predicate,
                                 ui::Node* within = nullptr);
    [[nodiscard]] std::vector<ui::Node*> all(const std::function<bool(const ui::Node&)>& predicate,
                                             ui::Node* within = nullptr);
    // The first node with this role and aria-label (under `within`, else anywhere).
    [[nodiscard]] ui::Node* by_role(std::string_view role, std::string_view label,
                                    ui::Node* within = nullptr);
    [[nodiscard]] ui::Node* by_class(std::string_view name, ui::Node* within = nullptr);

private:
    void pump();
    [[nodiscard]] ui::InputEvent pointer(ui::InputEventType type, float x, float y) const;

    std::optional<gallery::Resources> resources_;
    gallery::Scene<gallery::WaveCPage> scene_;
    std::string classes_;
    tessera::runtime::ManualClock clock_;
    tessera::runtime::RuntimeLoop loop_{clock_};
    std::unique_ptr<tessera::app::AppHost> host_;
    ui::InputPump pump_;
    BehaviorHost behavior_host_{pump_};
    std::unique_ptr<tessera::app::HostBehaviorBinding<gallery::WaveCPage, BehaviorHost>> behaviors_;
    double now_ = 0.0;
};

// The test groups: overlays (wavec_overlay_tests.cpp), forms and dates (wavec_runtime_tests.cpp).
void test_dialog();
void test_alert_dialog();
void test_popover();
void test_tooltip();
void test_menu();
void test_select();
void test_combobox();
void test_toast();
void test_calendar();
void test_datepicker();
void test_multiselector();
void test_complexselector();
void test_commandpalette();
void test_multiselector_sheet();
void test_powersearch_sheet();
void test_transferlistselector_sheet();
void test_multiselector_default();
void test_transferlist_reorder();
void test_transferlist_selector_default();
void test_powersearch_editor();
void test_multiselector_search();
void test_powersearch_owned();
void test_transferlist_locked_and_controlled();

} // namespace wavec
