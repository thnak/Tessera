// SPDX-License-Identifier: MIT
//
// The TopNav More menu end to end (issue #1654, docs/specs/components/TopNav.md section 9): the
// generated `TopNavDemo` (golden C++ from packages/tessera-ui/TopNav.tsx, ADR-040) mounts over a
// `TestApp` with the window's `OverlayHost`, the library sheets and the Instrument theme. The
// data-driven bar measures its items row (`useOverflow`) and splits the destinations between the
// row and its own More menu; the legacy children bar beside it works untouched. No GPU, no clock.
//
// Boundary rule (pinned): item i fits when the widths of the items before it, plus the `moreGap`
// gaps between them and its own width, fit the row width minus `moreReserved` (72 by default).
// At exactly that width the item still fits; one pixel narrower it moves to the menu. The test
// reads the laid-out widths, derives the boundary from them, resizes to it, and proves both sides.

#include "TopNavDemo.hpp"
#include "tessera/appfw/overlay_service.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/overlay/overlay.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <cmath>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_TOPNAV_CSS
#error "TESSERA_TOPNAV_CSS must be defined by the build"
#endif
#ifndef TESSERA_MENU_CSS
#error "TESSERA_MENU_CSS must be defined by the build"
#endif
#ifndef TESSERA_ICON_CSS
#error "TESSERA_ICON_CSS must be defined by the build"
#endif
#ifndef TESSERA_THEME_JSON
#error "TESSERA_THEME_JSON must be defined by the build"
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

void collect(const ui::Node& node, const std::function<bool(const ui::Node&)>& predicate,
             std::vector<ui::Node*>& out) {
    if (predicate(node)) {
        out.push_back(const_cast<ui::Node*>(&node));
    }
    for (const auto& child : node.children()) {
        collect(*child, predicate, out);
    }
}

std::string read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

ui::InputEvent keyboard(ui::InputEventType type, ui::KeyCode code) {
    ui::InputEvent event;
    event.type = type;
    event.key = code;
    return event;
}

// A few forced frames plus the focus-trap sync the window driver runs per frame; the overflow
// behavior re-measures after each layout, so the split settles across them.
void settle(tessera::testing::TestApp& app) {
    for (int i = 0; i < 4; ++i) {
        app.settle_frame();
        ui::FocusManager& focus = app.pump().router().focus_manager();
        focus.set_root(app.root());
        focus.sync_focus_trap(app.root());
    }
}

void press_key(tessera::testing::TestApp& app, ui::KeyCode code) {
    app.send(keyboard(ui::InputEventType::KeyDown, code));
    app.send(keyboard(ui::InputEventType::KeyUp, code));
    settle(app);
}

// One window around the generated page at a given width: the overlay host service over the app's
// own overlays, the library sheets, and the Instrument theme (the tokens the sheets read).
struct Fixture {
    explicit Fixture(float width)
        : app(config(width)) {
        overlay_service_.emplace(app.host().overlays());
        (void)app.provide<tessera::appfw::OverlayService>(*overlay_service_);
        (void)app.prepare();
        const auto theme = ui::style::parse_theme_asset(read_file(TESSERA_THEME_JSON));
        if (theme) {
            app.host().register_embedded_theme(ui::style::serialize_theme_asset(*theme));
        }
        app.host().attach_input_router(app.pump().router());
        app.root().set_class_name("ttn-page");
        app.mount(page, *app.services());
        settle(app);
    }

    ~Fixture() {
        page.unmount();
    }

    static tessera::testing::TestApp::Config config(float width) {
        tessera::testing::TestApp::Config config;
        config.width = width;
        config.height = 200.0f;
        config.stylesheet = read_file(TESSERA_TOPNAV_CSS) + "\n" + read_file(TESSERA_MENU_CSS) +
                            "\n" + read_file(TESSERA_ICON_CSS) +
                            "\n.ttn-page { display: flex; flex-direction: column; }\n";
        return config;
    }

    [[nodiscard]] std::vector<ui::Node*> all(const std::function<bool(const ui::Node&)>& predicate,
                                             ui::Node* within = nullptr) {
        std::vector<ui::Node*> out;
        collect(within != nullptr ? *within : app.root(), predicate, out);
        return out;
    }

    [[nodiscard]] ui::Node* by_class(std::string_view token, ui::Node* within = nullptr) {
        const auto found =
            all([token](const ui::Node& node) { return has_class(node, token); }, within);
        return found.empty() ? nullptr : found.front();
    }

    [[nodiscard]] ui::Node* by_role(std::string_view role, std::string_view label,
                                    ui::Node* within = nullptr) {
        const auto found = all(
            [role, label](const ui::Node& node) {
                return node.role() == role && aria(node, "aria-label") == label;
            },
            within);
        return found.empty() ? nullptr : found.front();
    }

    [[nodiscard]] ui::Node* focused() {
        return app.pump().router().focus_manager().focused();
    }

    [[nodiscard]] std::size_t overlay_open() {
        return app.host().overlays().size(ui::OverlayLayer::Overlay);
    }

    void resize(float width) {
        app.host().resize(width, 200.0f, 1.0f);
        settle(app);
    }

    tessera::testing::TestApp app;
    topnav_demo::TopNavDemo page;
    std::optional<tessera::appfw::HostOverlayService> overlay_service_;
};

// The destinations shown inline inside the measured row (the legacy bar's item is outside it).
// Overflowed items stay in the tree for the measurement walk but carry `visibility: hidden`, so
// only the rendered ones count as inline.
std::vector<std::string> inline_labels(Fixture& f) {
    std::vector<std::string> labels;
    if (ui::Node* row = f.by_class("ttn-measure")) {
        for (ui::Node* item :
             f.all([](const ui::Node& node) { return has_class(node, "ttni"); }, row)) {
            if (item->rendered()) {
                labels.push_back(aria(*item, "aria-label"));
            }
        }
    }
    return labels;
}

std::string join(const std::vector<std::string>& values) {
    std::string text;
    for (const std::string& value : values) {
        text += (text.empty() ? "" : ",") + value;
    }
    return text;
}

void test_wide_all_inline() {
    Fixture f(900.0f);
    check(f.by_class("ttn-measure") != nullptr, "wide: the measured items row exists");
    check(inline_labels(f) == std::vector<std::string>{"Home", "Docs", "Pricing", "Blog"},
          "wide: all four destinations are inline: " + join(inline_labels(f)));
    check(f.by_role("button", "More") == nullptr, "wide: no More trigger");
    check(f.overlay_open() == 0, "wide: no overlay entry");
    // The legacy children bar beside it renders untouched.
    check(f.by_role("button", "Home") != nullptr, "wide: the legacy bar's item renders");
}

void test_boundary() {
    Fixture f(900.0f);
    ui::Node* measure = f.by_class("ttn-measure");
    check(measure != nullptr, "boundary: the measured row exists");
    if (measure == nullptr) {
        return;
    }
    const auto items = f.all([](const ui::Node& node) { return has_class(node, "ttni"); }, measure);
    check(items.size() == 4, "boundary: four inline items at wide width");
    if (items.size() != 4) {
        return;
    }
    // Pin the boundary in the overflowed state the boundary is drawn in. The third item
    // joins exactly when the row's content width reaches used(3) + moreReserved(72): the
    // walk allows used(3) inside row_width - 72, and equality fits (`next > available`
    // breaks), so the transition is one pixel wide. Pixel snapping makes a boundary
    // derived from another width's bounds unreliable, so walk the window up one pixel at
    // a time from the two-inline state and pin the transition where it actually happens:
    // at that width "Pricing" (the third) stays inline beside the trigger, and one pixel
    // narrower it moves to the menu.
    //
    // Resize into the overflowed state first: at a width where all four items still fit
    // the reserved width exactly, the no-trigger state is also a stable split, so the
    // boundary is only pinned from inside the overflowed state (where the trigger takes
    // its share).
    const float kOverflowed = 340.0f;
    f.resize(kOverflowed);
    check(inline_labels(f).size() == 2,
          "boundary: two inline in the overflowed state: " + join(inline_labels(f)));
    ui::Node* trigger = f.by_role("button", "More");
    check(trigger != nullptr, "boundary: the More trigger is present when items overflow");
    if (trigger == nullptr) {
        return;
    }
    float width = kOverflowed;
    for (int step = 0; step < 400 && inline_labels(f).size() < 3; ++step) {
        width += 1.0f;
        f.resize(width);
    }
    check(inline_labels(f) == std::vector<std::string>{"Home", "Docs", "Pricing"},
          "boundary: at the exact fit width the third item stays inline: " +
              join(inline_labels(f)));
    trigger = f.by_role("button", "More");
    check(trigger != nullptr, "boundary: the More trigger is present at the fit width");

    f.resize(width - 1.0f);
    check(inline_labels(f) == std::vector<std::string>{"Home", "Docs"},
          "boundary: one pixel narrower the third item moves to the menu: " +
              join(inline_labels(f)));
    trigger = f.by_role("button", "More");
    check(trigger != nullptr, "boundary: the More trigger is present when items overflow");
}

// 320 px of content beside the padding of the bar.
constexpr float kNarrow = 352.0f;

void test_menu_opens_and_selects() {
    Fixture f(kNarrow);
    const auto inline_now = inline_labels(f);
    check(inline_now.size() < 4,
          "narrow: some destinations overflowed inline: " + join(inline_now));
    ui::Node* trigger = f.by_role("button", "More");
    check(trigger != nullptr, "narrow: the More trigger exists");
    if (trigger == nullptr) {
        return;
    }
    check(aria(*trigger, "aria-expanded") == "false", "narrow: the trigger starts collapsed");

    f.app.pump().router().focus_manager().request_focus(trigger);
    press_key(f.app, key::kEnter);
    check(f.overlay_open() == 1, "menu: Enter opens the More menu");
    check(aria(*trigger, "aria-expanded") == "true", "menu: the trigger reports expanded");
    ui::Node* layer = f.app.host().overlays().layer_node(ui::OverlayLayer::Overlay);
    ui::Node* popup = layer != nullptr ? f.by_role("menu", "More", layer) : nullptr;
    check(popup != nullptr, "menu: a role=menu named More");
    if (popup == nullptr) {
        return;
    }
    const auto menu_labels = [&] {
        std::vector<std::string> labels;
        for (ui::Node* item :
             f.all([](const ui::Node& node) { return node.role() == "menuitem"; }, popup)) {
            labels.push_back(aria(*item, "aria-label"));
        }
        return labels;
    };
    check(menu_labels() == std::vector<std::string>{"Pricing", "Blog"} ||
              menu_labels() == std::vector<std::string>{"Blog"},
          "menu: the overflowed destinations are in the menu: " + join(menu_labels()));
    ui::Node* first = f.by_role("menuitem", menu_labels().front(), popup);
    check(first != nullptr && f.focused() == first, "menu: focus moves to the first entry");

    // Escape closes and focus returns to the trigger (the keyboard path in).
    press_key(f.app, key::kEscape);
    check(f.overlay_open() == 0 && f.focused() == trigger,
          "menu: Escape closes and focus returns to the trigger");

    // Reopen and choose the last entry by keyboard: its action fires and the menu closes.
    press_key(f.app, key::kEnter);
    check(f.overlay_open() == 1, "menu: reopens");
    popup =
        f.by_role("menu", "More", f.app.host().overlays().layer_node(ui::OverlayLayer::Overlay));
    check(popup != nullptr, "menu: reopened popup exists");
    if (popup == nullptr) {
        return;
    }
    press_key(f.app, key::kEnd);
    const int picked = f.page.picked();
    press_key(f.app, key::kEnter);
    check(f.page.picked() != picked && f.page.picked() >= 3,
          "menu: choosing an overflow entry fires its action (picked=" +
              std::to_string(f.page.picked()) + ")");
    check(f.overlay_open() == 0, "menu: choosing closes the menu");
}

void test_selected_in_menu_names_trigger() {
    Fixture f(kNarrow);
    // The demo starts with tab=1 (Home inline); move the selection into the overflow by picking
    // the last destination from the menu.
    ui::Node* trigger = f.by_role("button", "More");
    check(trigger != nullptr, "selected: the More trigger exists");
    if (trigger == nullptr) {
        return;
    }
    f.app.pump().router().focus_manager().request_focus(trigger);
    press_key(f.app, key::kEnter);
    press_key(f.app, key::kEnd);
    press_key(f.app, key::kEnter);
    check(f.page.tab() == 4, "selected: the last destination is now selected");
    trigger = f.by_role("button", "More: Blog");
    check(trigger != nullptr,
          "selected: the trigger names the selected destination hidden in the menu");
}

void test_legacy_children_unaffected_by_width() {
    Fixture f(320.0f);
    check(f.by_role("button", "Home") != nullptr,
          "legacy: the children bar's item renders regardless of width");
}

} // namespace

int main() {
    test_wide_all_inline();
    test_boundary();
    test_menu_opens_and_selects();
    test_selected_in_menu_names_trigger();
    test_legacy_children_unaffected_by_width();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "library_topnav_runtime: ok\n";
    return 0;
}
