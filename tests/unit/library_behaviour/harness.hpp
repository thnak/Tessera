// SPDX-License-Identifier: MIT
//
// Shared harness of the library behaviour tests: one generated fixture page mounted over a
// `TestApp` with the window's `OverlayHost`, the library sheets and the Instrument theme. Input goes
// through the real `InputRouter`: pointer events hit-test the laid-out tree and keys follow focus.

#pragma once

#include "tessera/appfw/overlay_service.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/overlay/overlay.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace library_behaviour {

namespace ui = tessera::ui;
namespace key = tessera::ui::key;

inline int failures = 0;

inline void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

inline void check_eq(std::string_view actual, std::string_view expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << " (got \"" << actual << "\", want \""
                                << expected << "\")\n";
        ++failures;
    }
}

inline std::string aria(const ui::Node* node, std::string_view name) {
    if (node == nullptr) {
        return "<no node>";
    }
    for (const ui::AriaAttribute& attribute : node->aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return "<absent>";
}

inline bool has_class(const ui::Node& node, std::string_view token) {
    const std::string classes = " " + std::string(node.class_name()) + " ";
    return classes.find(" " + std::string(token) + " ") != std::string::npos;
}

// Drawn and reachable: no ancestor is `display: none` or hidden.
inline bool shown(const ui::Node* node) {
    for (const ui::Node* at = node; at != nullptr; at = at->parent()) {
        if (!at->rendered()) {
            return false;
        }
    }
    return node != nullptr;
}

template <typename Predicate>
void collect(ui::Node& node, const Predicate& predicate, std::vector<ui::Node*>& out) {
    if (predicate(node)) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect(*child, predicate, out);
    }
}

// The text of every shown text run under `node`, joined with `|`.
inline std::string text_of(ui::Node* node) {
    std::string out;
    if (node == nullptr) {
        return out;
    }
    std::vector<ui::Node*> runs;
    collect(
        *node,
        [](const ui::Node& at) {
            return at.paint_data().has_value() && !at.paint_data()->text.empty();
        },
        runs);
    for (const ui::Node* run : runs) {
        if (shown(run)) {
            out += (out.empty() ? "" : "|") + std::string(run->paint_data()->text);
        }
    }
    return out;
}

inline std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    check(in.good(), "readable: " + path);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

template <typename Page> struct Fixture {
    explicit Fixture(std::initializer_list<const char*> sheets)
        : app(config(sheets)) {
        overlay_service.emplace(app.host().overlays());
        (void)app.template provide<tessera::appfw::OverlayService>(*overlay_service);
        (void)app.prepare();
        const auto theme = ui::style::parse_theme_asset(
            read_file(std::string(TESSERA_LIBRARY_DIR) + "/themes/instrument.theme.json"));
        check(theme.has_value(), "the Instrument theme parses");
        if (theme) {
            app.host().register_embedded_theme(ui::style::serialize_theme_asset(*theme));
        }
        app.host().attach_input_router(app.pump().router());
        app.root().set_class_name("page");
        // A page that reaches no service takes the plain mount.
        if constexpr (requires { page.mount(*app.services()); }) {
            app.mount(page, *app.services());
        } else {
            app.mount(page);
        }
        settle();
    }

    ~Fixture() {
        page.unmount();
    }

    static tessera::testing::TestApp::Config config(std::initializer_list<const char*> sheets) {
        tessera::testing::TestApp::Config config;
        config.width = 800.0f;
        config.height = 2400.0f; // tall enough that no control of a page is clipped away
        for (const char* sheet : sheets) {
            config.stylesheet += read_file(std::string(TESSERA_LIBRARY_DIR) + "/" + sheet) + "\n";
        }
        config.stylesheet += ".page { display: flex; flex-direction: column; gap: 4px; }\n";
        return config;
    }

    // A few forced frames plus the focus-trap sync the window driver runs per frame.
    void settle() {
        for (int i = 0; i < 4; ++i) {
            app.settle_frame();
            (void)app.pump_once();
            ui::FocusManager& focus = app.pump().router().focus_manager();
            focus.set_root(app.root());
            focus.sync_focus_trap(app.root());
        }
    }

    // The window tree followed by the overlay and modal layers.
    template <typename Predicate> std::vector<ui::Node*> all(const Predicate& predicate) {
        std::vector<ui::Node*> out;
        collect(app.root(), predicate, out);
        for (const ui::OverlayLayer layer : {ui::OverlayLayer::Overlay, ui::OverlayLayer::Modal}) {
            if (ui::Node* node = app.host().overlays().layer_node(layer)) {
                if (node->parent() == nullptr) {
                    collect(*node, predicate, out);
                }
            }
        }
        return out;
    }

    // The first shown node with `role` and accessible name `label`.
    ui::Node* by(std::string_view role, std::string_view label) {
        for (ui::Node* node : all([&](const ui::Node& at) {
                 return at.role() == role && aria(&at, "aria-label") == label;
             })) {
            if (shown(node)) {
                return node;
            }
        }
        return nullptr;
    }

    std::size_t count_role(std::string_view role) {
        std::size_t count = 0;
        for (ui::Node* node : all([&](const ui::Node& at) { return at.role() == role; })) {
            count += shown(node) ? 1u : 0u;
        }
        return count;
    }

    ui::Node* by_class(std::string_view token) {
        const auto found = all([&](const ui::Node& at) { return has_class(at, token); });
        return found.empty() ? nullptr : found.front();
    }

    // The callback record the fixture page publishes as the name of its `status` node.
    std::string log() {
        const auto found = all([](const ui::Node& at) { return at.role() == "status"; });
        if (found.empty()) {
            return "<no status>";
        }
        const std::string record = aria(found.front(), "aria-label");
        return record == "<absent>" ? "" : record; // an empty name is not stored
    }

    // The callbacks that ran since the last call.
    std::string calls() {
        const std::string now = log();
        std::string fresh = now.substr(std::min(seen, now.size()));
        seen = now.size();
        return fresh;
    }

    void send(ui::InputEvent event) {
        event.timestamp_s = app.now();
        app.send(event);
    }

    // A primary mouse press and release at the node's centre.
    void click(ui::Node* node) {
        check(node != nullptr, "click: the target exists");
        if (node == nullptr) {
            return;
        }
        const auto box = node->world_bounds();
        click_at(box.x + box.width / 2.0f, box.y + box.height / 2.0f);
    }

    void click_at(float x, float y) {
        ui::InputEvent event;
        event.x = x;
        event.y = y;
        event.is_primary = true;
        event.type = ui::InputEventType::PointerMove;
        send(event);
        event.button = ui::PointerButton::Left;
        event.type = ui::InputEventType::PointerDown;
        send(event);
        event.type = ui::InputEventType::PointerUp;
        send(event);
        settle();
    }

    void press(ui::KeyCode code, ui::Modifier modifiers = ui::Modifier::None) {
        ui::InputEvent event;
        event.key = code;
        event.modifiers = modifiers;
        event.type = ui::InputEventType::KeyDown;
        send(event);
        event.type = ui::InputEventType::KeyUp;
        send(event);
        settle();
    }

    void tab() {
        press(key::kTab);
    }

    void back_tab() {
        press(key::kTab, ui::Modifier::Shift);
    }

    void type(char32_t codepoint) {
        ui::InputEvent event;
        event.type = ui::InputEventType::Text;
        event.text_codepoint = static_cast<std::uint32_t>(codepoint);
        event.text[0] = static_cast<char>(codepoint);
        event.text_size = 1;
        send(event);
        settle();
    }

    void focus(ui::Node* node) {
        check(node != nullptr && app.pump().router().focus_manager().request_focus(node),
              "focus: the target takes focus");
        settle();
    }

    ui::Node* focused() {
        return app.pump().router().focus_manager().focused();
    }

    // The accessible name of the focused node.
    std::string at() {
        return focused() == nullptr ? "<none>" : aria(focused(), "aria-label");
    }

    // `count` Tab presses from the focused node, as the names visited.
    std::string tab_walk(int count) {
        std::string out;
        for (int i = 0; i < count; ++i) {
            tab();
            out += (out.empty() ? "" : ",") + at();
        }
        return out;
    }

    std::size_t open_overlays() {
        return app.host().overlays().size(ui::OverlayLayer::Overlay);
    }

    std::size_t open_modals() {
        return app.host().overlays().size(ui::OverlayLayer::Modal);
    }

    tessera::testing::TestApp app;
    Page page;
    std::optional<tessera::appfw::HostOverlayService> overlay_service;
    std::size_t seen = 0;
};

} // namespace library_behaviour
