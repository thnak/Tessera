// SPDX-License-Identifier: MIT
//
// Catalogue runtime tests, part 1: the content, layout, fields, navigation and marks pages through
// the generated components, with real input, layout and overlays (wavec_fixture.hpp). Each check is
// what a person using the page would notice; the component contracts have their own library tests.

#include "catalogue_tests.hpp"

namespace catalogue {
namespace {

using ui::OverlayLayer;
namespace key = tessera::ui::key;

template<typename Page> using Fixture = wavec::PageFixture<Page>;

void test_content() {
    Fixture<gallery::ContentPage> f;
    if (!f.ok()) {
        check(false, "content: the page builds");
        return;
    }
    f.click(*f.by_role("link", "1, RFC 9110"));
    check(f.page().follows() == 1, "citation: a press follows it");
    f.click(*f.by_role("link", "Withdrawn"));
    check(f.page().follows() == 1, "citation: a disabled one does nothing");

    ui::Node* build = f.by_role("button", "Build");
    check(build != nullptr && aria(*build, "aria-expanded") == "false", "metadata: starts closed");
    f.click(*build);
    check(aria(*build, "aria-expanded") == "true", "metadata: a press opens the list");

    ui::Node* created = f.by_role("group", "Created");
    check(f.by_role("button", "8 Dec 2026 10:30", created) != nullptr,
          "timestamp: the formatted date is the visible text");
    check(f.by_role("button", "Never") != nullptr, "timestamp: no date shows the empty label");

    ui::Node* empty = f.by_role("group", "No picture");
    check(f.by_class("ticon-path", empty) != nullptr, "thumbnail: the empty frame draws an icon");
    f.click(*f.by_role("button", "Remove January"));
    check(f.by_role("group", "January") == nullptr, "thumbnail: remove takes it away");
}

void test_layout() {
    Fixture<gallery::LayoutPage> f;
    if (!f.ok()) {
        check(false, "layout: the page builds");
        return;
    }
    ui::Node* back = f.by_role("button", "Back");
    check(f.by_class("ticon-path", back) != nullptr, "app bar: the back button draws its icon");
    f.click(*back);
    check(f.page().backs() == 1, "app bar: back reports");

    f.frame();
    f.frame();
    ui::Node* labels = f.by_role("list", "Labels");
    ui::Node* more = f.by_role("status", "3 more", labels);
    check(more != nullptr && more->world_bounds().width > 0.0f,
          "overflow list: counts the items that do not fit: " +
              aria(*f.by_class("tofl-more", labels), "aria-label"));

    ui::Node* handle = f.by_role("slider", "Panel width");
    f.focus(*handle);
    f.key(key::kArrowRight);
    check(aria(*handle, "aria-valuenow") == "176" && f.page().width() == 176,
          "resizable: ArrowRight grows by one step: " + aria(*handle, "aria-valuenow"));
    f.key(key::kHome);
    check(aria(*handle, "aria-valuenow") == "80", "resizable: Home goes to the minimum");

    f.click(*f.by_role("option", "Drafts"));
    check(f.page().item() == 2 && aria(*f.by_role("option", "Drafts"), "aria-selected") == "true",
          "item: a press selects the option");
    f.click(*f.by_role("option", "Archive"));
    check(f.page().item() == 2, "item: a disabled option does nothing");
}

void test_fields() {
    Fixture<gallery::FieldsPage> f;
    if (!f.ok()) {
        check(false, "fields: the page builds");
        return;
    }
    const auto shows = [&](std::string_view text) {
        return f.find([&](const ui::Node& node) { return text_of(&node) == text; }) != nullptr;
    };
    f.click(*f.by_role("button", "Check form"));
    check(shows("Enter an address"), "field: the page's check shows as the field error");

    f.click(*f.by_role("button", "Increase Seats"));
    check(f.page().amount() == 4 && shows("4 of 10"),
          "number input: a step reports the value: " + std::to_string(f.page().amount()) + ", " +
              text_of(f.by_class("tni-help")));

    ui::Node* city =
        f.find([](const ui::Node& node) { return wavec::has_class(node, "ttyp-input"); });
    f.focus(*city);
    f.edit_text("Hu");
    ui::Node* list = f.by_role("listbox", "City", f.layer(OverlayLayer::Overlay));
    check(list != nullptr, "typeahead: typing opens the matches");
    if (list != nullptr) {
        f.click(*f.by_role("option", "Hue", list));
    }
    check(f.page().city() == 2, "typeahead: a pick reports its number");

    f.click(*f.by_role("button", "Remove Bug"));
    check(f.page().labels().size() == 1, "tokenizer: a token can be removed");
    check(shows("Optional"), "tokenizer: the end content slot shows");

    ui::Node* entry =
        f.find([](const ui::Node& node) { return wavec::has_class(node, "ttk-input"); });
    f.focus(*entry);
    f.edit_text("x");
    f.key(key::kBackspace);
    check(f.page().labels().size() == 1, "tokenizer: Backspace on typed text keeps the tokens");
    f.key(key::kBackspace);
    check(f.page().labels().empty(), "tokenizer: Backspace on an empty input removes the last one");

    f.click(*f.by_role("button", "Add host"));
    check(f.page().hosts().size() == 3 && f.by_class("tlinp-add-off") != nullptr,
          "list input: adds a row up to its maximum");
    f.click(*f.by_role("button", "Remove Host 1"));
    check(f.page().hosts().size() == 2 && f.page().hosts().front() == "b.example",
          "list input: removes the row that was pressed");

    ui::Node* zone = f.by_role("button", "Resume Browse");
    check(zone != nullptr && f.by_class("ticon-path", zone) != nullptr,
          "file input: the zone draws its icon");
    if (zone != nullptr) {
        f.click(*zone);
    }
    check(shows("resume.pdf"), "file input: the picked name shows");

    f.click(*f.by_role("checkbox", "Push"));
    check(f.page().toggled() == 1, "checkbox list: reports the row");
    f.click(*f.by_role("button", "Open report"));
    check(f.page().opened() == 1, "clickable card: a press reports");
    f.click(*f.by_role("checkbox", "Star"));
    check(!f.page().starred(), "selectable card: a press clears it");
    f.click(*f.by_role("radio", "Company"));
    check(f.page().plan() == 3, "card group: one choice at a time");
}

void test_markdown() {
    Fixture<gallery::MarkdownPage> f;
    if (!f.ok()) {
        check(false, "markdown: the page builds");
        return;
    }
    ui::Node* doc =
        f.find([](const ui::Node& node) { return aria(node, "aria-label") == "Release notes"; });
    check(doc != nullptr, "markdown: the document is named");
    check(f.find([](const ui::Node& node) { return node.role() == "link"; }, doc) != nullptr,
          "markdown: a link is a link");
    check(f.find([](const ui::Node& node) { return node.role() == "table"; }, doc) != nullptr,
          "markdown: the table renders");
}

void test_navigation() {
    Fixture<gallery::NavigationPage> f;
    if (!f.ok()) {
        check(false, "navigation: the page builds");
        return;
    }
    ui::Node* bar = f.by_role("navigation", "Primary");
    check(bar->world_bounds().x + bar->world_bounds().width <= 776.0f,
          "top nav: the bar keeps inside the page");
    f.click(*f.by_role("button", "Docs", bar));
    check(f.page().tab() == "docs", "top nav: a press selects");

    f.frame();
    f.frame();
    ui::Node* sections = f.by_role("navigation", "Sections");
    const auto shown =
        f.all([](const ui::Node& node) { return wavec::has_class(node, "ttni-shown"); }, sections);
    check(!shown.empty() && shown.size() < 5,
          "top nav: a narrow bar shows what fits: " + std::to_string(shown.size()));

    ui::Node* toggle = f.by_role("button", "Open menu");
    check(f.by_class("ticon-path", toggle) != nullptr, "mobile nav: the toggle draws its icon");
    f.click(*toggle);
    ui::Node* modal = f.layer(OverlayLayer::Modal);
    f.click(*f.by_role("button", "People", modal));
    check(f.page().dest() == "people", "mobile nav: a destination reports");
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Modal) == 0, "mobile nav: Escape closes the drawer");

    f.click(*f.by_role("button", "Products"));
    f.click(*f.by_role("menuitem", "Charts", f.layer(OverlayLayer::Overlay)));
    check(f.page().dest() == "charts" && f.open_in(OverlayLayer::Overlay) == 0,
          "heading menu: a pick reports and closes");

    ui::Node* outline = f.by_role("navigation", "Contents");
    f.click(*f.by_role("link", "Linux", outline));
    check(f.page().heading() == 3 &&
              aria(*f.by_role("link", "Linux", outline), "aria-current") != "false",
          "outline: a press moves the mark");

    ui::Node* spy = f.by_role("navigation", "On this page");
    check(aria(*f.by_role("link", "Overview", spy), "aria-current") != "false",
          "scroll spy: the first section is marked before any scroll");
    f.click(*f.by_role("link", "Install", spy));
    check(aria(*f.by_role("link", "Install", spy), "aria-current") != "false",
          "scroll spy: a press moves the mark");

    f.click(*f.by_role("button", "Page 4 of 5"));
    check(f.page().page() == 4, "page control: a dot reports its page");
}

void test_marks() {
    Fixture<gallery::MarksPage> f;
    if (!f.ok()) {
        check(false, "marks: the page builds");
        return;
    }
    check(f.by_role("img", "EU: 42, 30 to 55") != nullptr, "error bar: its values are its name");
    check(f.by_role("img", "Tue: open 54, high 70, low 40, close 44, down") != nullptr,
          "candlestick: its values are its name");
    ui::Node* map = f.by_role("group", "Office map");
    ui::Node* zoom = f.by_role("button", "Zoom in", map);
    check(zoom->world_bounds().x > map->world_bounds().x + map->world_bounds().width * 0.5f,
          "map: the zoom buttons sit at the end edge");
    f.click(*zoom);
    check(f.page().zoom() == 4, "map: a zoom button reports");
}

} // namespace
} // namespace catalogue

int main() {
    catalogue::test_content();
    catalogue::test_layout();
    catalogue::test_fields();
    catalogue::test_markdown();
    catalogue::test_navigation();
    catalogue::test_marks();
    catalogue::test_menus();
    catalogue::test_context_menu();
    catalogue::test_hover_surfaces();
    catalogue::test_panels();
    catalogue::test_lightbox();
    catalogue::test_tour();
    catalogue::test_toasts();
    catalogue::test_range_calendar();
    catalogue::test_picker_keys();
    catalogue::test_banner_calendar();
    catalogue::test_form_tag_select();
    catalogue::test_form_tag_inputs();
    catalogue::test_color_picker();
    return wavec::failures == 0 ? 0 : 1;
}
