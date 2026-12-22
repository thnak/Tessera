// SPDX-License-Identifier: MIT
//
// Runtime tests of the Notes app, part two (see notes_app_tests.cpp): sort and filters, a big
// library, the settings page, the catalogs and accessible names, and narrow and tiny windows. Run
// from the project root.

#include "test_support.hpp"

#include "seed.hpp"

#include <cmath>
#include <string>

namespace {

using namespace notes_test;
namespace key = tessera::ui::key;

void test_sort_filter_and_tags() {
    NotesApp app;
    app.build();
    seed_into(app, 14);
    app.go("/notebook/0");
    testing::expect(app.tap_in("tools", "Title"), "the Title sort chip is tappable");
    const std::vector<std::string> by_title = service_titles(app);
    bool sorted = by_title.size() > 4;
    for (std::size_t i = 4; i < by_title.size(); ++i) {
        sorted = sorted && notes::lower(by_title[i - 1]) <= notes::lower(by_title[i]);
    }
    testing::expect(by_title[0] == "Groceries" && by_title[1] == "Release checklist" && sorted,
                    "pinned notes first, then by title: " + titles(app));
    testing::expect(app.service().prefs().sort == "title", "the sort is a persisted preference");
    testing::expect(app.tap_in("tools", "Created") && app.service().prefs().sort == "created",
                    "Created sort");
    testing::expect(app.tap_in("tools", "Updated") && app.service().prefs().sort == "updated",
                    "Updated sort");

    testing::expect(app.tap_in("tools", "Pinned"), "the Pinned chip is tappable");
    testing::expect(app.service().prefs().pinned_only && app.service().rows().get().size() == 3 &&
                        app.service().rows().get()[2].pin == "*",
                    "only pinned notes remain: " + titles(app));
    testing::expect(app.tap_in("tools", "Pinned") && !app.service().prefs().pinned_only,
                    "the chip toggles off");

    // A tag in the sidebar filters the list; its chip clears it.
    testing::expect(has_text(app.root(), "work") && has_text(app.root(), "Tags"),
                    "the sidebar lists the tags");
    testing::expect(app.tap_in("sidebar", "recipe"), "a tag row is tappable");
    testing::expect(app.service().rows().get().size() == 3 &&
                        app.service().info().get().tag == "recipe",
                    "the tag filters the list: " + titles(app));
    const Node* chip = find_role(app.root(), "button", "Clear tag filter");
    testing::expect(chip != nullptr && app.tap_node(chip) &&
                        app.service().info().get().tag.empty() &&
                        app.service().rows().get().size() == 13,
                    "the tag chip's remove button clears the filter");
    testing::expect(app.tap_in("sidebar", "work") && app.tap_in("sidebar", "work") &&
                        app.service().info().get().tag.empty(),
                    "a second click on the tag clears it too");
}

void test_a_big_library_only_realizes_what_fits() {
    NotesApp app;
    app.build();
    seed_into(app, 5000);
    app.go("/notebook/0");
    const int realized = count_class(app.root(), "row");
    testing::expect(app.service().rows().get().size() == 4096 && realized > 4 && realized < 40,
                    "5000 notes realize a handful of rows, not all: " + std::to_string(realized));
    testing::expect(
        app.service().info().get().shown == 4096 && app.service().info().get().more > 0 &&
            has_text(app.root(), std::to_string(app.service().info().get().more) +
                                     " more notes are not shown. Narrow the view or search."),
        "a view past the virtual list's cap says how many rows it left out: " + joined(app.root()));
    app.service().search("Roadmap");
    app.settle_frame();
    app.sync_rows();
    testing::expect(app.service().rows().get().size() > 100 && count_class(app.root(), "row") < 40,
                    "a search over 5000 notes is a long virtual list too");
}

// --- settings ------------------------------------------------------------------------------------

void test_settings_and_scale() {
    NotesApp app;
    app.build();
    seed_into(app, 14);
    app.go("/settings");
    testing::expect(
        has_text(app.root(), "Appearance") && has_text(app.root(), "Dark theme") &&
            has_text(app.root(), "Language") && has_text(app.root(), "Default notebook") &&
            has_text(app.root(), "Export notes") && has_text(app.root(), "Keyboard shortcuts"),
        "the settings sections: " + joined(app.root()));
    testing::expect(find_class(app.root(), "app") != nullptr &&
                        has_class(*find_class(app.root(), "app"), "scale-m"),
                    "the root starts at the normal text size");
    testing::expect(app.tap_in("detail", "Large") &&
                        app.app_root().ui().state().get().scale == "l" &&
                        has_class(*find_class(app.root(), "app"), "scale-l"),
                    "the text size is a class of the root");
    testing::expect(app.tap_in("detail", "Small") &&
                        has_class(*find_class(app.root(), "app"), "scale-s"),
                    "small");
    testing::expect(app.tap_in("detail", "Dark theme") && app.app_root().ui().state().get().dark,
                    "the theme switch sets the store");

    testing::expect(app.service().prefs().default_notebook == 1,
                    "the default notebook starts as the inbox");
    testing::expect(app.tap_in("detail", "Personal") && app.service().prefs().default_notebook == 4,
                    "the default notebook is a setting");
    app.go("/notebook/0");
    app.ctrl('N');
    testing::expect(app.service().current().get().notebook == 4,
                    "a new note goes to the default notebook");
    app.service().close_editor();

    app.go("/settings");
    testing::expect(app.tap_in("detail", "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t") &&
                        app.app_root().locale().language() == "vi" &&
                        app.app_root().ui().state().get().lang == "vi",
                    "Vietnamese is selectable");
    testing::expect(has_text(app.root(), "C\xC3\xA0i \xC4\x91\xE1\xBA\xB7t") &&
                        has_text(app.root(), "Ph\xC3\xADm t\xE1\xBA\xAFt"),
                    "the chrome and the sections are Vietnamese: " + joined(app.root()));
    app.go("/notebook/0");
    testing::expect(has_text(app.root(), "T\xE1\xBA\xA5t c\xE1\xBA\xA3 ghi ch\xC3\xBA") &&
                        has_text(app.root(), "\xC4\x90\xC3\xA3 l\xC6\xB0u"),
                    "the list and the status bar follow: " + joined(app.root()));
}

void test_every_catalog_key_exists_in_both_languages() {
    NotesApp app;
    app.build();
    auto& locale = app.app_root().locale();
    for (const char* key :
         {"app.title", "side.all", "save.dirty", "settings.keys_list", "edit.tags_hint",
          "trash.none", "detail.pick", "confirm.purge", "status.notebook_added", "list.welcome"}) {
        locale.change_language("en");
        const std::string en = tessera::appfw::LocaleService::message(&locale, key, {});
        locale.change_language("vi");
        const std::string vi = tessera::appfw::LocaleService::message(&locale, key, {});
        testing::expect(en != key && vi != key && !en.empty() && !vi.empty() && en != vi,
                        std::string("the key ") + key + " is translated: " + en + " / " + vi);
    }
}

// --- accessibility and small windows
// ---------------------------------------------------------------

void test_every_control_has_a_name() {
    NotesApp app;
    app.build();
    seed_into(app, 14);
    for (const char* route :
         {"/notebook/0", "/notebook/0/note/14", "/trash", "/search", "/settings"}) {
        app.go(route);
        const Node* bad = nameless_control(app.root());
        testing::expect(bad == nullptr,
                        std::string("a control without an accessible name on ") + route + ": " +
                            (bad != nullptr
                                 ? std::string(bad->role()) + " " + std::string(bad->class_name())
                                 : ""));
        const Node* key = untranslated_label(app.root());
        testing::expect(key == nullptr, std::string("a label that is still a catalog key on ") +
                                            route + ": " +
                                            (key != nullptr ? aria(*key, "aria-label") : ""));
    }
    testing::expect(find_role(app.root(), "textbox", "Search notes (Ctrl+F)") != nullptr ||
                        find_class(app.root(), "search") != nullptr,
                    "the search field is named");
    app.go("/notebook/0");
    testing::expect(find_role(app.root(), "button", "New note") != nullptr &&
                        find_role(app.root(), "list", "Notes") != nullptr &&
                        find_role(app.root(), "navigation", "Notebooks and tags") != nullptr,
                    "landmarks and buttons carry their names");
}

// The notebooks and tags are library SidebarItems: a nested notebook is indented, the count is text
// and the description, and the open notebook is the current destination.
void test_sidebar_items() {
    NotesApp app;
    app.build();
    seed_into(app, 14);
    app.go("/notebook/0");
    const Node* pane = find_class(app.root(), "sidebar");
    if (!testing::expect(pane != nullptr, "the navigation pane exists")) {
        return;
    }
    const Node* all = find_role(*pane, "button", "All notes");
    const Node* work = find_role(*pane, "button", "Work");
    const Node* plans = find_role(*pane, "button", "Plans");
    if (!testing::expect(all != nullptr && work != nullptr && plans != nullptr,
                         "the notebooks are buttons named by their titles")) {
        return;
    }
    testing::expect(find_role(*pane, "group", "Notebooks") != nullptr &&
                        find_role(*pane, "group", "Tags") != nullptr,
                    "the notebooks and the tags are named groups");
    testing::expect(aria(*all, "aria-current") == "page" && aria(*work, "aria-current") == "false",
                    "All notes is the current destination");
    // One of the seeded notes is in the trash, so 14 notes count 13.
    const Node* count = find_class(*all, "tsbi-count");
    testing::expect(count != nullptr && has_text(*count, "13") && !count->element_id().empty() &&
                        aria(*all, "aria-describedby") == count->element_id(),
                    "the note count is shown and described: " + joined(*all));
    seed_into(app, 20);
    app.settle_frame();
    testing::expect(has_text(*all, "19") && !has_text(*all, "13"),
                    "the count follows the library: " + joined(*all));
    work = find_role(*pane, "button", "Work");
    plans = find_role(*pane, "button", "Plans");
    if (!testing::expect(work != nullptr && plans != nullptr, "the notebooks are still listed")) {
        return;
    }
    const Node* work_label = find_text_node(*work, "Work");
    const Node* plans_label = find_text_node(*plans, "Plans");
    testing::expect(
        work_label != nullptr && plans_label != nullptr &&
            std::abs(plans_label->world_bounds().x - work_label->world_bounds().x - 12.0f) < 0.5f,
        "the nested notebook is indented by one step");
    testing::expect(app.tap_in("sidebar", "Plans"), "the nested notebook is tappable");
    plans = find_role(*find_class(app.root(), "sidebar"), "button", "Plans");
    testing::expect(plans != nullptr && aria(*plans, "aria-current") == "page",
                    "the opened notebook becomes the current destination");
}

void test_top_bar_is_one_control_height() {
    NotesApp app;
    app.build();
    seed_into(app, 6);
    app.go("/notebook/0");
    // Issue #1278: the search field and the bar's actions were different heights (the field 32, the
    // `sm` buttons 26). They now share the compact control height, so every box in the bar is
    // equal.
    const Node* search = find_class(app.root(), "search");
    const Node* settings = find_class(app.root(), "nav");
    const Node* new_note = find_role(app.root(), "button", "New note");
    const Node* theme = find_role(app.root(), "button", "Theme");
    if (!testing::expect(search != nullptr && settings != nullptr && new_note != nullptr &&
                             theme != nullptr,
                         "the top bar has the search field and its three actions")) {
        return;
    }
    const float height = search->world_bounds().height;
    const auto same = [height](const Node& node) {
        const float other = node.world_bounds().height;
        return other > 0.0f && std::abs(other - height) < 0.5f;
    };
    testing::expect(same(*new_note), "the New note button matches the field height (" +
                                         std::to_string(new_note->world_bounds().height) + " vs " +
                                         std::to_string(height) + ")");
    testing::expect(same(*settings), "the Settings control matches the field height (" +
                                         std::to_string(settings->world_bounds().height) + " vs " +
                                         std::to_string(height) + ")");
    testing::expect(same(*theme), "the Theme button matches the field height (" +
                                      std::to_string(theme->world_bounds().height) + " vs " +
                                      std::to_string(height) + ")");
}

void test_narrow_and_tiny_windows_never_crash() {
    for (const auto& size : {std::pair{420.0f, 700.0f}, std::pair{320.0f, 240.0f},
                             std::pair{120.0f, 90.0f}, std::pair{40.0f, 30.0f}}) {
        NotesApp app(size.first, size.second);
        app.build();
        seed_into(app, 60);
        for (const char* route : {"/notebook/0", "/notebook/0/note/55", "/trash", "/search",
                                  "/settings", "/notebook/2"}) {
            app.go(route);
            app.settle_frame();
        }
        app.service().search("note");
        app.ctrl('N');
        app.chord(key::kEscape);
        app.service().toggle_menu();
        app.settle_frame();
        testing::expect(app.service().info().get().menu,
                        "the menu toggles at " + std::to_string(static_cast<int>(size.first)));
        testing::expect(!app.root().children().empty(),
                        "the scene is still there at " +
                            std::to_string(static_cast<int>(size.first)));
    }
    NotesApp narrow(420.0f, 700.0f);
    narrow.build();
    seed_into(narrow, 14);
    narrow.go("/notebook/0");
    const Node* body = find_class(narrow.root(), "body");
    testing::expect(body != nullptr && has_class(*body, "menu-closed") &&
                        has_class(*body, "is-listing"),
                    "the narrow layout starts with the list and the menu closed");
    testing::expect(narrow.tap_in("bar", "Menu") &&
                        has_class(*find_class(narrow.root(), "body"), "menu-open"),
                    "the Menu button opens the sidebar");
    testing::expect(narrow.tap_in("sidebar", "Work") &&
                        has_class(*find_class(narrow.root(), "body"), "menu-closed"),
                    "choosing a notebook closes it");
    narrow.service().open_selected();
    narrow.settle_frame();
    testing::expect(has_class(*find_class(narrow.root(), "body"), "is-editing"),
                    "opening a note switches the narrow layout to the detail");
}

} // namespace

int main() {
    test_sort_filter_and_tags();
    test_a_big_library_only_realizes_what_fits();
    test_settings_and_scale();
    test_every_catalog_key_exists_in_both_languages();
    test_every_control_has_a_name();
    test_sidebar_items();
    test_top_bar_is_one_control_height();
    test_narrow_and_tiny_windows_never_crash();
    return testing::failures();
}
