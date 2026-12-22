// SPDX-License-Identifier: MIT
//
// What the Notes tests share: the TestApp fixture over the real composition root
// (src/app_root.hpp), the helpers that read the scene (texts, classes, roles) and the ones that
// drive it (taps, key chords, a click at a point). Run from the project root: the stylesheets and
// locales are read from there.
#pragma once

#include "App.hpp"
#include "app_root.hpp"
#include "seed.hpp"

#include "tessera/appfw/shell.hpp"
#include "tessera/appfw/shell_fake.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace notes_test {

namespace testing = tessera::testing;
using tessera::ui::Modifier;
using tessera::ui::Node;

inline std::string read_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

inline std::string stylesheet() {
    std::string css;
    for (const char* sheet : {"button.css", "switch.css", "radio.css", "divider.css", "layout.css",
                              "card.css", "textfield.css", "banner.css", "chip.css", "tabs.css",
                              "alertdialog.css", "icon.css", "sidebar.css"}) {
        css += read_text(std::string("packages/tessera-ui/") + sheet) + "\n";
    }
    for (const char* sheet : {"ui/app.css", "ui/detail.css", "ui/narrow.css"}) {
        css += read_text(sheet) + "\n";
    }
    return css;
}

// --- reading the scene ---------------------------------------------------------------------------

inline void collect(const Node& node, std::vector<std::string>& out) {
    if (node.paint_data().has_value() && !node.paint_data()->text.empty()) {
        out.push_back(node.paint_data()->text);
    }
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

inline std::vector<std::string> texts(const Node& root) {
    std::vector<std::string> out;
    collect(root, out);
    return out;
}

inline std::string joined(const Node& root) {
    std::string out;
    for (const std::string& text : texts(root)) {
        out += (out.empty() ? "" : "|") + text;
    }
    return out;
}

inline bool has_text(const Node& root, std::string_view needle) {
    for (const std::string& text : texts(root)) {
        if (text == needle) {
            return true;
        }
    }
    return false;
}

inline int count_text(const Node& root, std::string_view needle) {
    int count = 0;
    for (const std::string& text : texts(root)) {
        count += text == needle ? 1 : 0;
    }
    return count;
}

inline const Node* find_text_node(const Node& node, std::string_view needle) {
    if (node.paint_data().has_value() && node.paint_data()->text == needle) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const Node* found = find_text_node(*child, needle)) {
            return found;
        }
    }
    return nullptr;
}

// The first node whose class list names `class_name` (a whole token, not a prefix).
inline bool has_class(const Node& node, std::string_view class_name) {
    const std::string_view classes = node.class_name();
    std::size_t at = classes.find(class_name);
    while (at != std::string_view::npos) {
        const bool start = at == 0 || classes[at - 1] == ' ';
        const std::size_t end = at + class_name.size();
        if (start && (end == classes.size() || classes[end] == ' ')) {
            return true;
        }
        at = classes.find(class_name, at + 1);
    }
    return false;
}

inline const Node* find_class(const Node& node, std::string_view class_name) {
    if (has_class(node, class_name)) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const Node* found = find_class(*child, class_name)) {
            return found;
        }
    }
    return nullptr;
}

inline int count_class(const Node& node, std::string_view class_name) {
    int count = has_class(node, class_name) ? 1 : 0;
    for (const auto& child : node.children()) {
        count += count_class(*child, class_name);
    }
    return count;
}

inline std::string aria(const Node& node, std::string_view name) {
    for (const auto& pair : node.aria_attributes()) {
        if (pair.name == name) {
            return std::string(pair.value);
        }
    }
    return {};
}

// The node of role `role` named `label` (the accessible name).
inline const Node* find_role(const Node& node, std::string_view role, std::string_view label) {
    if (node.role() == role && aria(node, "aria-label") == label) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const Node* found = find_role(*child, role, label)) {
            return found;
        }
    }
    return nullptr;
}

// Every control that takes input must have an accessible name; returns the first one that has none.
inline const Node* nameless_control(const Node& node) {
    const std::string_view role = node.role();
    const bool control = role == "button" || role == "checkbox" || role == "radio" ||
                         role == "tab" || role == "switch" || role == "textbox";
    if (control && aria(node, "aria-label").empty()) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const Node* found = nameless_control(*child)) {
            return found;
        }
    }
    return nullptr;
}

// A label that is still an i18n key ("side.add"): the t() of a prop that was never refreshed.
inline bool looks_like_key(const std::string& label) {
    if (label.find('.') == std::string::npos || label.find(' ') != std::string::npos) {
        return false;
    }
    for (const char c : label) {
        if (!((c >= 'a' && c <= 'z') || c == '.' || c == '_')) {
            return false;
        }
    }
    return true;
}

inline const Node* untranslated_label(const Node& node) {
    if (looks_like_key(aria(node, "aria-label"))) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const Node* found = untranslated_label(*child)) {
            return found;
        }
    }
    return nullptr;
}

// --- the app under test
// ---------------------------------------------------------------------------

class NotesApp final : public testing::TestApp {
  public:
    explicit NotesApp(float width = 900.0f, float height = 620.0f)
        : testing::TestApp(config(width, height)) {
        // The real app installs the Instrument theme before it builds (main.cpp configure_theme);
        // without it the cascade has the built-in default only, whose tokens the sample's CSS does
        // not define, so every `var(--space-*)`/`var(--control-height-*)` is unresolved. A layout
        // assertion over those tokens (issue #1278) needs the real theme here too.
        if (const auto asset = tessera::ui::style::parse_theme_asset(
                read_text("packages/tessera-ui/themes/instrument.theme.json"));
            asset) {
            host().register_embedded_theme(tessera::ui::style::serialize_theme_asset(*asset));
            (void)host().set_theme("instrument-light");
        }
        notes::AppRootConfig root_config;
        // A clock that moves a minute per call, so a saved note's stamp is predictable and orders.
        root_config.now = [tick = 0]() mutable {
            char text[32];
            std::snprintf(text, sizeof text, "2026-11-29 10:%02d", tick++ % 60);
            return std::string(text);
        };
        auto composed = notes::AppRoot::create(scheduler(), root_config);
        if (!composed) {
            std::cerr << "fixture: " << composed.error() << "\n";
            std::exit(1);
        }
        root_ = std::move(*composed);
        shell_fake_ = std::make_unique<tessera::appfw::FakeShell>(completions(), clock());
        attach(*shell_fake_);
        shell_ = std::make_unique<tessera::appfw::ShellService>(tessera::appfw::ShellConfig{},
                                                                *shell_fake_, completions());
    }

    void build_scene() override {
        root_->attach_overlays(host().overlays());
        mount(app_, root_->services());
    }

    // The router publishes its location at the frame boundary, so read it after a settled frame.
    [[nodiscard]] std::string path() {
        settle_frame();
        return std::string(root_->router().pathname().get());
    }

    [[nodiscard]] notes::AppRoot& app_root() { return *root_; }
    [[nodiscard]] notes::NotesService& service() { return root_->notes(); }
    [[nodiscard]] tessera::appfw::FakeShell& shell_fake() { return *shell_fake_; }
    [[nodiscard]] tessera::appfw::ShellService& shell() { return *shell_; }

    // The state main.cpp starts in: the route pushed, rows realized.
    void go(std::string_view path) {
        app_root().router().push(path);
        settle_frame();
        sync_rows();
    }

    // The host realizes the virtual rows after layout; this only lets the frame settle.
    void sync_rows() { settle_frame(); }

    // The state edge applies in one frame and the overlay host mounts or retires the entry at the
    // next frame boundary, so a confirmation check needs one more settled frame after the click or
    // key that changed `info.confirm`.
    void settle_overlay() { settle_frame(); }

    void chord(tessera::ui::KeyCode key, Modifier modifiers = Modifier::None) {
        tessera::ui::InputEvent event;
        event.type = tessera::ui::InputEventType::KeyDown;
        event.key = key;
        event.modifiers = modifiers;
        send(event);
        settle_frame();
        sync_rows();
    }

    void ctrl(char letter) { chord(static_cast<tessera::ui::KeyCode>(letter), Modifier::Control); }

    // Taps by geometry, the way a pointer does: the nodes a component instance creates in a list
    // share an automation id, so tap(id) would always find the first.
    bool tap_node(const Node* node) {
        if (node == nullptr) {
            return false;
        }
        // A target below a scroll container's fold is unreachable by a pointer until the
        // container scrolls it into view (what tabbing/focus does for a keyboard user); reveal it
        // first, then click where it now paints.
        (void)tessera::ui::scroll_into_view(const_cast<Node&>(*node));
        settle_frame();
        const auto bounds = node->world_bounds();
        if (bounds.width <= 0.0f || bounds.height <= 0.0f) {
            return false; // not laid out: display none, or a collapsed box
        }
        click_at(bounds.x + bounds.width * 0.5f, bounds.y + bounds.height * 0.5f);
        return true;
    }

    // The first text equal to `text` anywhere, or only below the first node of class `scope`.
    bool tap_text(std::string_view text) { return tap_node(find_text_node(root(), text)); }
    bool tap_in(std::string_view scope, std::string_view text) {
        const Node* where = find_class(root(), scope);
        return where != nullptr && tap_node(find_text_node(*where, text));
    }

    // A click at a point of the window, optionally with Ctrl held (the list reads the position).
    void click_at(float x, float y, bool with_ctrl = false) {
        const Modifier modifiers = with_ctrl ? Modifier::Control : Modifier::None;
        for (const auto type :
             {tessera::ui::InputEventType::PointerMove, tessera::ui::InputEventType::PointerDown,
              tessera::ui::InputEventType::PointerUp}) {
            tessera::ui::InputEvent event;
            event.type = type;
            event.x = x;
            event.y = y;
            event.pointer_id = 0;
            event.pointer_kind = tessera::ui::PointerKind::Mouse;
            event.button = tessera::ui::PointerButton::Left;
            event.is_primary = true;
            event.modifiers = modifiers;
            event.timestamp_s = now();
            send(event);
        }
        settle_frame();
        sync_rows();
    }

    // Clicks the middle of the realized row `index` of the list (a ListRow, ui/ListRow.tsx), or its
    // lead.
    bool click_row(int index, bool with_ctrl = false) {
        std::vector<const Node*> rows;
        collect_rows(root(), rows);
        if (index < 0 || index >= static_cast<int>(rows.size())) {
            return false;
        }
        // "with_ctrl" stands for the check gesture: a click on the row's lead (a callback prop
        // takes one parameter, so a ListRow cannot tell Ctrl+click apart).
        const Node* target = rows[static_cast<std::size_t>(index)];
        if (with_ctrl) {
            target = find_class(*target, "row-lead");
        }
        const auto bounds = target->world_bounds();
        click_at(bounds.x + bounds.width * 0.5f, bounds.y + bounds.height * 0.5f);
        return true;
    }

    bool type_into(const Node* field, std::string_view text) {
        const bool typed = field != nullptr && type_text(field->automation_id(), text);
        sync_rows();
        return typed;
    }

    bool type_into_class(std::string_view class_name, std::string_view text) {
        return type_into(find_class(root(), class_name), text);
    }

    // Row texts of the realized list rows, in order.
    std::vector<std::string> row_titles() {
        std::vector<std::string> titles;
        collect_titles(root(), titles);
        return titles;
    }

  private:
    static void collect_rows(const Node& node, std::vector<const Node*>& out) {
        if (has_class(node, "row")) {
            out.push_back(&node);
            return;
        }
        for (const auto& child : node.children()) {
            collect_rows(*child, out);
        }
    }

    static void collect_titles(const Node& node, std::vector<std::string>& out) {
        if (has_class(node, "row")) {
            if (const Node* title = find_class(node, "row-title");
                title != nullptr && title->paint_data()) {
                out.push_back(title->paint_data()->text);
                return;
            }
        }
        for (const auto& child : node.children()) {
            collect_titles(*child, out);
        }
    }

    static Config config(float width, float height) {
        Config result;
        result.width = width;
        result.height = height;
        result.stylesheet = stylesheet();
        return result;
    }

    std::unique_ptr<notes::AppRoot> root_;
    notes::App app_;
    std::unique_ptr<tessera::appfw::FakeShell> shell_fake_;
    std::unique_ptr<tessera::appfw::ShellService> shell_;
};

inline void seed_into(NotesApp& app, int count) { app.service().load(notes::seed_library(count)); }

// The titles of every row the service lists, in order (the realized rows are only what fits).
inline std::vector<std::string> service_titles(NotesApp& app) {
    std::vector<std::string> out;
    for (const auto& row : app.service().rows().get()) {
        out.push_back(row.title.empty() ? row.tpre + row.thit + row.tpost : row.title);
    }
    return out;
}

inline std::string titles(NotesApp& app) {
    std::string out;
    for (const std::string& title : app.row_titles()) {
        out += (out.empty() ? "" : ",") + title;
    }
    return out;
}

} // namespace notes_test
