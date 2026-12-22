// SPDX-License-Identifier: MIT
//
// Catalogue runtime tests, part 2: the overlays page (`OverlaysPage`). Every surface opens on the
// window's overlay host from the control the page shows, reports to the page and closes again.

#include "catalogue_tests.hpp"

namespace catalogue {

namespace {

using Fixture = wavec::PageFixture<gallery::OverlaysPage>;
using ui::OverlayLayer;
namespace key = tessera::ui::key;

} // namespace

void test_menus() {
    Fixture f;
    ui::Node* file = f.by_role("button", "File");
    if (!f.ok() || file == nullptr) {
        check(false, "menus: the page builds");
        return;
    }
    f.click(*file);
    ui::Node* menu = f.by_role("menu", "File", f.layer(OverlayLayer::Overlay));
    check(menu != nullptr && aria(*file, "aria-expanded") == "true", "dropdown: opens a menu");
    f.click(*f.by_role("menuitem", "Open"));
    check(f.page().picked() == "open", "dropdown: an item reports");
    check(f.open_in(OverlayLayer::Overlay) == 0, "dropdown: a pick closes it");

    f.click(*f.by_role("button", "Row actions"));
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.page().picked() == "open",
          "more menu: Escape closes without a pick");
}

void test_context_menu() {
    Fixture f;
    ui::Node* area = f.by_role("group", "Canvas area");
    if (!f.ok() || area == nullptr) {
        check(false, "context menu: the page builds");
        return;
    }
    const tessera::rendering::rhi::Rect box = area->world_bounds();
    f.secondary_press_at(box.x + 40.0f, box.y + 20.0f);
    ui::Node* menu = f.by_role("menu", "Canvas", f.layer(OverlayLayer::Overlay));
    check(menu != nullptr, "context menu: a secondary press opens it");
    if (menu != nullptr) {
        check(menu->world_bounds().x >= box.x + 39.0f, "context menu: at the pointer");
        f.click(*f.by_role("menuitem", "Paste"));
    }
    check(f.page().picked() == "paste" && f.open_in(OverlayLayer::Overlay) == 0,
          "context menu: a pick reports and closes");
}

void test_hover_surfaces() {
    Fixture f;
    ui::Node* card = f.by_role("button", "Tessera");
    ui::Node* tip = f.by_role("button", "About the quota");
    if (!f.ok() || card == nullptr || tip == nullptr) {
        check(false, "hover: the page builds");
        return;
    }
    f.hover(*card);
    check(f.by_class("thc-card", f.layer(OverlayLayer::Overlay)) != nullptr,
          "hover card: opens under the pointer");
    ui::Node* follow = f.by_role("button", "Follow");
    if (follow != nullptr) {
        f.click(*follow);
    }
    check(f.page().picked() == "follow", "hover card: the pointer can reach its action");
    f.key(key::kEscape);

    check(f.by_class("ticon-path", tip) != nullptr, "info tip: the trigger draws its icon");
    f.click(*tip);
    check(text_of(f.by_class("tinf-text", f.layer(OverlayLayer::Overlay))) ==
              "Resets on the first of each month.",
          "info tip: a press opens the text");
}

void test_panels() {
    Fixture f;
    ui::Node* open = f.by_role("button", "Open drawer");
    if (!f.ok() || open == nullptr) {
        check(false, "panels: the page builds");
        return;
    }
    f.click(*open);
    ui::Node* drawer = f.by_role("region", "Filters", f.layer(OverlayLayer::Modal));
    check(drawer != nullptr && wavec::is_within(f.focused(), drawer),
          "drawer: opens in the modal layer with focus inside");
    check(drawer != nullptr && drawer->world_bounds().height == 640.0f &&
              drawer->world_bounds().width == 200.0f,
          "drawer: the full height of the window and a quarter of its width");
    f.key(key::kEscape);
    check(!f.page().drawer() && f.open_in(OverlayLayer::Modal) == 0, "drawer: Escape closes it");

    f.click(*f.by_role("button", "Share"));
    ui::Node* sheet = f.by_class("tbsh", f.layer(OverlayLayer::Modal));
    check(sheet != nullptr && sheet->world_bounds().width == 800.0f,
          "bottom sheet: the width of the window");
    f.click(*f.by_role("button", "Copy link"));
    check(!f.page().sheet() && f.open_in(OverlayLayer::Modal) == 0,
          "bottom sheet: its action closes it");

    f.click(*f.by_role("button", "Check out"));
    check(f.by_role("button", "Pay") == nullptr, "switcher: starts on the first panel");
    f.click(*f.by_role("button", "Continue to payment"));
    check(f.page().step() == 2 && f.by_role("button", "Pay") != nullptr,
          "switcher: shows the second panel");
    f.advance(1.0);
    f.click(*f.by_role("button", "Pay"));
    check(!f.page().checkout(), "switcher: the last action closes it");
}

void test_lightbox() {
    Fixture f;
    ui::Node* open = f.by_role("button", "View photos");
    if (!f.ok() || open == nullptr) {
        check(false, "lightbox: the page builds");
        return;
    }
    f.click(*open);
    ui::Node* viewer = f.by_role("region", "Photos", f.layer(OverlayLayer::Modal));
    check(viewer != nullptr && text_of(f.by_class("tlbx-caption", viewer)) == "January",
          "lightbox: opens on the first photo");
    check(wavec::is_within(f.focused(), viewer), "lightbox: focus moves inside");
    check(viewer != nullptr && viewer->world_bounds().width == 720.0f &&
              viewer->world_bounds().height == 576.0f,
          "lightbox: 90% of the window");
    f.click(*f.by_role("button", "Next", viewer));
    check(f.page().photo() == 2 && text_of(f.by_class("tlbx-caption", viewer)) == "July",
          "lightbox: Next shows the next photo");
    check(f.by_role("button", "Next", viewer) == nullptr, "lightbox: the last photo has no Next");
    f.key(key::kArrowRight);
    check(f.page().photo() == 2, "lightbox: ArrowRight stops at the last photo");
    f.key(key::kArrowLeft);
    check(f.page().photo() == 1, "lightbox: ArrowLeft from a button inside shows the previous one");
    f.key(key::kArrowRight);
    check(f.page().photo() == 2, "lightbox: ArrowRight shows the next one");
    f.key(key::kEscape);
    check(!f.page().viewer(), "lightbox: Escape closes it");
}

void test_tour() {
    Fixture f;
    ui::Node* start = f.by_role("button", "Start tour");
    if (!f.ok() || start == nullptr) {
        check(false, "tour: the page builds");
        return;
    }
    f.click(*start);
    ui::Node* tour = f.by_role("dialog", "Getting started", f.layer(OverlayLayer::Modal));
    check(tour != nullptr && f.page().stop() == 1, "tour: opens on the first stop");
    f.click(*f.by_role("button", "Next", tour));
    check(f.page().stop() == 2, "tour: Next advances");
    tour = f.by_role("dialog", "Getting started", f.layer(OverlayLayer::Modal));
    check(f.by_role("button", "Next", tour) == nullptr, "tour: the last stop has no Next");
    f.key(key::kEscape);
    check(!f.page().tour() && f.open_in(OverlayLayer::Modal) == 0, "tour: Escape ends it");
}

void test_toasts() {
    Fixture f;
    ui::Node* save = f.by_role("button", "Save and sync");
    if (!f.ok() || save == nullptr) {
        check(false, "toasts: the page builds");
        return;
    }
    f.click(*save);
    f.click(*f.by_role("button", "Go offline"));
    ui::Node* results = f.by_role("group", "Results", f.layer(OverlayLayer::Toast));
    ui::Node* connection = f.by_role("group", "Connection", f.layer(OverlayLayer::Toast));
    check(results != nullptr && connection != nullptr, "toasts: one region per edge");
    if (results == nullptr || connection == nullptr) {
        return;
    }
    check(connection->world_bounds().y > results->world_bounds().y,
          "toasts: the bottom region sits below the top one");
    f.advance(12.0);
    check(!f.page().saved() && !f.page().synced(), "toasts: the results time out");
}

} // namespace catalogue
