// SPDX-License-Identifier: MIT
//
// Runtime tests of the Notes app with the TestApp kit (docs/guides/testing-your-app.md): no window,
// no Vulkan, no font. They mount the generated App over the same composition root main.cpp builds
// (src/app_root.hpp), drive it with taps, typed text and key chords through the real input pump,
// and check the scene, the services and what reaches the (fake) file system. Run from the project
// root.

#include "App.hpp"
#include "app_root.hpp"
#include "persistence.hpp"

#include "tessera/appfw/filesystem_fake.hpp"
#include "tessera/appfw/storage.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace testing = tessera::testing;
using tessera::ui::Node;

std::string read_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string stylesheet() {
    std::string css;
    for (const char* sheet : {"button.css", "switch.css", "radio.css", "divider.css", "layout.css",
                              "card.css", "textfield.css"}) {
        css += read_text(std::string("packages/tessera-ui/") + sheet) + "\n";
    }
    return css + read_text("ui/app.css");
}

void collect(const Node& node, std::vector<std::string>& out) {
    if (node.paint_data().has_value() && !node.paint_data()->text.empty()) {
        out.push_back(node.paint_data()->text);
    }
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

std::vector<std::string> texts(const Node& root) {
    std::vector<std::string> out;
    collect(root, out);
    return out;
}

bool has_text(const Node& root, std::string_view needle) {
    for (const std::string& text : texts(root)) {
        if (text == needle) {
            return true;
        }
    }
    return false;
}

const Node* find_text_node(const Node& node, std::string_view needle) {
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

const Node* find_class(const Node& node, std::string_view class_name) {
    if (node.class_name() == class_name) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const Node* found = find_class(*child, class_name)) {
            return found;
        }
    }
    return nullptr;
}

std::string joined(const Node& root) {
    std::string out;
    for (const std::string& text : texts(root)) {
        out += (out.empty() ? "" : "|") + text;
    }
    return out;
}

// The app under test: the generated root over the real composition root. `now` is fixed, so a saved
// note's date is a constant.
class NotesApp final : public testing::TestApp {
  public:
    NotesApp() : testing::TestApp(config()) {
        notes::AppRootConfig root_config;
        root_config.now = [] { return std::string("2026-11-29 09:00"); };
        auto composed = notes::AppRoot::create(scheduler(), root_config);
        if (!composed) {
            std::cerr << "fixture: " << composed.error() << "\n";
            std::exit(1);
        }
        root_ = std::move(*composed);
    }

    void build_scene() override { mount(app_, root_->services()); }

    [[nodiscard]] notes::AppRoot& app_root() { return *root_; }

    void go(std::string_view path) {
        app_root().router().push(path);
        settle_frame();
    }

    void chord(tessera::ui::KeyCode key, tessera::ui::Modifier modifiers) {
        tessera::ui::InputEvent event;
        event.type = tessera::ui::InputEventType::KeyDown;
        event.key = key;
        event.modifiers = modifiers;
        send(event);
        settle_frame();
    }

    bool tap_text(std::string_view text) {
        const Node* node = find_text_node(root(), text);
        const bool tapped = node != nullptr && tap(node->automation_id());
        return tapped;
    }

    // A click at the centre of `node`. The rows of a list share their automation ids (every row's
    // title has the same one), so a row is addressed by where it is, not by id.
    bool tap_at(const Node& node) {
        const auto bounds = node.world_bounds();
        const double stamp = now();
        double step = 0.0;
        for (const auto type :
             {tessera::ui::InputEventType::PointerMove, tessera::ui::InputEventType::PointerDown,
              tessera::ui::InputEventType::PointerUp}) {
            tessera::ui::InputEvent event;
            event.type = type;
            event.timestamp_s = stamp + step;
            step += 0.001;
            event.x = bounds.x + bounds.width * 0.5f;
            event.y = bounds.y + bounds.height * 0.5f;
            event.pointer_kind = tessera::ui::PointerKind::Mouse;
            event.button = tessera::ui::PointerButton::Left;
            event.is_primary = true;
            send(event);
        }
        settle_frame();
        return true;
    }

    bool type_into(const Node* field, std::string_view text) {
        const bool typed = field != nullptr && type_text(field->automation_id(), text);
        return typed;
    }

  private:
    static Config config() {
        Config result;
        result.width = 900.0f;
        result.height = 620.0f;
        result.stylesheet = stylesheet();
        return result;
    }

    std::unique_ptr<notes::AppRoot> root_;
    notes::App app_;
};

// --- pure pieces ---------------------------------------------------------------------------------

void test_text_formats() {
    std::vector<notes::Note> notes{
        {2, "Tab\there", "line one\nline \\ two", "2026-11-29 09:00", ""},
        {1, "Ideas", "", "2026-11-28 10:00", ""}};
    const auto parsed = notes::parse_notes(notes::format_notes(notes));
    testing::expect(parsed.has_value() && *parsed == notes,
                    "notes survive the text format with tabs, newlines and backslashes");
    testing::expect(!notes::parse_notes("garbage").has_value(), "a foreign header is rejected");
    testing::expect(!notes::parse_notes("notes-v1\nx\ty").has_value(),
                    "a short record is rejected");

    notes::gen::NotesUi prefs{"find\tme", true, "vi"};
    using Store = tessera::store::NotesUiStore;
    testing::expect(Store::persist_decode(Store::persist_encode(prefs)) == prefs,
                    "prefs survive the generated persist codec");
}

void test_catalogs_and_languages() {
    NotesApp app;
    app.build();
    notes::AppRoot& root = app.app_root();
    auto& locale = root.locale();
    testing::expect(tessera::appfw::LocaleService::message(&locale, "nav.settings", {}) ==
                        "Settings",
                    "the default catalog is English");
    testing::expect(locale.change_language("vi"), "Vietnamese is a supported language");
    testing::expect(tessera::appfw::LocaleService::message(&locale, "nav.settings", {}) ==
                        "C\xC3\xA0i \xC4\x91\xE1\xBA\xB7t",
                    "the Vietnamese catalog answers");
    testing::expect(tessera::appfw::LocaleService::message(&locale, "list.empty", {}) !=
                        "list.empty",
                    "a key present in both catalogs never shows as a key");
}

void test_service_rules() {
    NotesApp app;
    app.build();
    notes::NotesService& notes = app.app_root().notes();
    notes.open(0);
    app.settle_frame();
    notes.commit();
    testing::expect(notes.all().empty(), "a note without a title is not saved");
    notes.edit_title("Alpha");
    notes.edit_body("first");
    notes.commit();
    notes.open(0);
    app.settle_frame();
    notes.edit_title("Beta");
    notes.commit();
    testing::expect(notes.all().size() == 2 && notes.all()[0].title == "Beta" &&
                        notes.all()[0].id == 2 && notes.all()[1].id == 1,
                    "ids count up and the newest note is first");
    testing::expect(notes.items().get().size() == 2 && notes.count().get() == 2,
                    "the rows and the count follow");
    app.go("/");
    notes.search("alp");
    testing::expect(notes.items().get().size() == 1 && notes.items().get()[0].title == "Alpha",
                    "search matches a title case-insensitively");
    notes.search("FIRST");
    testing::expect(notes.items().get().size() == 1, "search matches the body too");
    notes.search("");
    notes.move(1);
    testing::expect(notes.items().get()[1].marker != "" && notes.items().get()[0].marker == "",
                    "move puts the selection marker on the second row");
    notes.move(5);
    testing::expect(notes.items().get()[1].marker != "", "the selection stops at the last row");
    notes.open_selected();
    app.settle_frame();
    testing::expect(notes.current().get().id == 1 && notes.current().get().body == "first",
                    "open_selected loads the selected note into the draft");
    notes.remove_current();
    testing::expect(notes.all().size() == 1 && notes.all()[0].title == "Beta",
                    "remove drops the open note");
}

// --- the UI --------------------------------------------------------------------------------------

void test_empty_list_and_new_note_flow() {
    NotesApp app;
    app.build();
    app.go("/");
    testing::expect(has_text(app.root(), "Search notes") ||
                        find_class(app.root(), "search") != nullptr,
                    "the list route shows the search field: " + joined(app.root()));
    testing::expect(has_text(app.root(), "No notes") &&
                        has_text(app.root(), "No notes yet. Press Ctrl+N to write one."),
                    "an empty app says so: " + joined(app.root()));

    // Ctrl+N is a window shortcut of the layout: it opens a blank note on the detail route.
    app.chord(static_cast<tessera::ui::KeyCode>('N'), tessera::ui::Modifier::Control);
    testing::expect(has_text(app.root(), "Note 0") && has_text(app.root(), "A title is required"),
                    "Ctrl+N opens the editor on /note/0: " + joined(app.root()));

    const Node* title = find_class(app.root(), "ttf-input");
    testing::expect(title != nullptr, "the editor has a title field");
    if (title != nullptr) {
        testing::expect(app.type_into(title, "Buy milk"), "text goes to the title field");
    }
    testing::expect(app.app_root().notes().current().get().title == "Buy milk",
                    "typing edits the draft in the service");
    testing::expect(!has_text(app.root(), "A title is required"), "the validation message clears");

    // Ctrl+S commits while the field still has focus (allowInTextInput).
    app.chord(static_cast<tessera::ui::KeyCode>('S'), tessera::ui::Modifier::Control);
    testing::expect(app.app_root().notes().all().size() == 1, "Ctrl+S saves the note");

    testing::expect(app.tap_text("Back"), "Back is tappable");
    testing::expect(has_text(app.root(), "Buy milk") && has_text(app.root(), "1 note") &&
                        has_text(app.root(), "2026-11-29 09:00"),
                    "the list shows the saved note and the count: " + joined(app.root()));
}

void test_keyboard_navigation_and_delete() {
    NotesApp app;
    app.build();
    notes::NotesService& notes = app.app_root().notes();
    notes.load(
        {{2, "Second", "b", "2026-11-28 10:00", ""}, {1, "First", "a", "2026-11-27 10:00", ""}});
    app.go("/");
    testing::expect(has_text(app.root(), "2 notes"),
                    "the bar counts the notes: " + joined(app.root()));
    app.chord(tessera::ui::key::kArrowDown, tessera::ui::Modifier::None);
    app.chord(tessera::ui::key::kEnter, tessera::ui::Modifier::None);
    testing::expect(has_text(app.root(), "Note 1") && notes.current().get().title == "First",
                    "Down then Enter opens the second row: " + joined(app.root()));
    testing::expect(app.tap_text("Delete"), "Delete is tappable");
    testing::expect(notes.all().size() == 1 && has_text(app.root(), "Second") &&
                        !has_text(app.root(), "First"),
                    "delete removes the note and returns to the list: " + joined(app.root()));
}

// A row is a component in a VirtualList (issues #1218, #1219): the host realized it without the app
// calling anything, and a click on it opens the note it shows.
void test_a_row_opens_its_note_on_click() {
    NotesApp app;
    app.build();
    notes::NotesService& notes = app.app_root().notes();
    notes.load(
        {{2, "Second", "b", "2026-11-28 10:00", ""}, {1, "First", "a", "2026-11-27 10:00", ""}});
    app.go("/");
    testing::expect(has_text(app.root(), "Second") && has_text(app.root(), "First"),
                    "the host realized both rows: " + joined(app.root()));
    const Node* first = find_text_node(app.root(), "First");
    testing::expect(first != nullptr && app.tap_at(*first), "a row is tappable");
    testing::expect(has_text(app.root(), "Note 1") && notes.current().get().title == "First",
                    "clicking the second row opens that note: " + joined(app.root()));
}

void test_search_field_filters_and_persists_in_the_store() {
    NotesApp app;
    app.build();
    app.app_root().notes().load({{2, "Groceries", "", "d", ""}, {1, "Ideas", "", "d", ""}});
    app.go("/");
    const Node* search = find_class(app.root(), "search");
    testing::expect(search != nullptr && app.type_into(search, "gro"), "typing in the search");
    testing::expect(app.app_root().notes().items().get().size() == 1 &&
                        app.app_root().ui().state().get().query == "gro",
                    "the service filters and the store remembers the text");
    testing::expect(has_text(app.root(), "Groceries") && !has_text(app.root(), "Ideas"),
                    "the list shows only the match: " + joined(app.root()));
}

void test_theme_and_language() {
    NotesApp app;
    app.build();
    app.go("/");
    testing::expect(app.tap_text("Theme"), "the theme button is tappable");
    testing::expect(app.app_root().ui().state().get().dark,
                    "the toggle sets the store's dark flag");
    app.go("/settings");
    testing::expect(has_text(app.root(), "Settings") && has_text(app.root(), "Dark theme") &&
                        has_text(app.root(), "Language"),
                    "the settings route shows its sections: " + joined(app.root()));
    testing::expect(app.tap_text("Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t"), "Vietnamese is selectable");
    testing::expect(app.app_root().locale().language() == "vi" &&
                        app.app_root().ui().state().get().lang == "vi",
                    "the choice changes the locale and the store");
    testing::expect(has_text(app.root(), "C\xC3\xA0i \xC4\x91\xE1\xBA\xB7t"),
                    "the bar is now Vietnamese: " + joined(app.root()));
}

// --- persistence ---------------------------------------------------------------------------------

void test_notes_and_prefs_survive_a_restart() {
    NotesApp app;
    app.build();
    tessera::appfw::StorageConfig storage_config;
    storage_config.root = "data";
    (void)app.files().create_directory("data");
    tessera::appfw::Storage storage(storage_config, app.executor(), app.files());
    notes::Persistence persistence(storage, app.app_root().notes(), app.app_root().ui());
    persistence.load(nullptr, nullptr);
    app.settle(); // the first launch finds nothing

    notes::NotesService& notes = app.app_root().notes();
    notes.open(0);
    app.settle_frame();
    notes.edit_title("Persisted");
    notes.edit_body("across launches");
    notes.commit();
    app.app_root().ui().setDark(true);
    app.app_root().ui().setLang("vi");
    app.settle();
    testing::expect(persistence.saves_completed() >= 2, "the note and the prefs were written");

    // A second launch over the same files: its own scheduler, services and store.
    tessera::ui::UpdateScheduler scheduler2;
    notes::AppRootConfig config2;
    config2.now = [] { return std::string(); };
    auto second = notes::AppRoot::create(scheduler2, config2);
    testing::expect(second.has_value(), "the second composition root builds");
    if (!second) {
        return;
    }
    tessera::appfw::Storage storage2(storage_config, app.executor(), app.files());
    notes::Persistence persistence2(storage2, (*second)->notes(), (*second)->ui());
    persistence2.load(nullptr, nullptr);
    app.settle();
    (void)scheduler2.flush();
    testing::expect((*second)->notes().all().size() == 1 &&
                        (*second)->notes().all()[0].title == "Persisted" &&
                        (*second)->notes().all()[0].body == "across launches",
                    "the note is back after a restart");
    testing::expect((*second)->ui().state().get().dark &&
                        (*second)->ui().state().get().lang == "vi",
                    "the store's state is back after a restart");
}

} // namespace

int main() {
    test_text_formats();
    test_catalogs_and_languages();
    test_service_rules();
    test_empty_list_and_new_note_flow();
    test_keyboard_navigation_and_delete();
    test_a_row_opens_its_note_on_click();
    test_search_field_filters_and_persists_in_the_store();
    test_theme_and_language();
    test_notes_and_prefs_survive_a_restart();
    return testing::failures();
}
