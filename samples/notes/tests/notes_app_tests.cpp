// SPDX-License-Identifier: MIT
//
// Runtime tests of the Notes app with the TestApp kit (docs/guides/testing-your-app.md): no window,
// no Vulkan, no font. They mount the generated App over the same composition root main.cpp builds,
// drive it with taps, typed text, key chords and clicks through the real input pump, and check the
// scene and the services. One test per feature; run from the project root.

#include "test_support.hpp"

#include "seed.hpp"

#include <string>

namespace {

using namespace notes_test;
namespace key = tessera::ui::key;

// --- first launch and the editor -------------------------------------------------------------

void test_first_launch_shows_a_hint() {
    NotesApp app;
    app.build();
    app.go("/notebook/0");
    testing::expect(has_text(app.root(), "Welcome to Notes") &&
                        has_text(app.root(), "No notes yet. Press Ctrl+N to write your first one."),
                    "a first launch explains itself: " + joined(app.root()));
    testing::expect(has_text(app.root(), "All notes") && has_text(app.root(), "Saved") &&
                        has_text(app.root(), "0 of 0 notes"),
                    "the chrome is there on an empty library: " + joined(app.root()));
    testing::expect(has_text(app.root(), "New note"), "there is a New note button");
}

void test_new_note_flow() {
    NotesApp app;
    app.build();
    app.go("/notebook/0");
    app.ctrl('N');
    testing::expect(app.path() == "/notebook/0/note/0",
                    "Ctrl+N opens a blank note on the nested route: " + app.path());
    testing::expect(has_text(app.root(), "A title is required") && has_text(app.root(), "Write") &&
                        has_text(app.root(), "Preview"),
                    "the editor shows its form: " + joined(app.root()));

    const Node* title = find_class(app.root(), "ttf-input");
    testing::expect(title != nullptr && app.type_into(title, "Buy milk"),
                    "text goes to the title field");
    testing::expect(app.service().current().get().title == "Buy milk",
                    "typing edits the draft in the service");
    testing::expect(has_text(app.root(), "Unsaved changes") &&
                        !has_text(app.root(), "A title is required"),
                    "the draft is dirty and the validation clears: " + joined(app.root()));

    app.ctrl('S'); // allowInTextInput: saves while the field has focus
    testing::expect(app.service().library().entries.size() == 1, "Ctrl+S saves the note");
    const notes::Entry& saved = app.service().library().entries[0];
    testing::expect(saved.id == 1 && saved.created == saved.updated &&
                        saved.notebook == notes::kInbox,
                    "a new note gets an id, a creation time and the default notebook");
    testing::expect(app.path() == "/notebook/0/note/1",
                    "the route names the saved note: " + app.path());
    testing::expect(has_text(app.root(), "Note saved") && has_text(app.root(), "Saved") &&
                        !has_text(app.root(), "Unsaved changes"),
                    "the status bar confirms: " + joined(app.root()));

    testing::expect(app.tap_text("Back"), "Back is tappable");
    testing::expect(app.path() == "/notebook/0" && has_text(app.root(), "Buy milk") &&
                        has_text(app.root(), "1 note"),
                    "Back returns to the list, which shows the note: " + joined(app.root()));
}

void test_empty_title_is_not_saved_and_back_autosaves() {
    NotesApp app;
    app.build();
    app.go("/notebook/0");
    app.service().new_note();
    app.service().edit_body("only a body");
    app.service().commit();
    testing::expect(app.service().library().entries.empty(), "a note without a title is not saved");
    app.service().edit_title("Titled");
    app.service().edit_body("with words in it");
    app.service().close_editor(); // leaving a dirty draft saves it
    app.settle_frame();
    testing::expect(app.service().library().entries.size() == 1 &&
                        app.service().library().entries[0].title == "Titled",
                    "leaving a dirty draft with a title autosaves it: " +
                        std::to_string(app.service().library().entries.size()) + " " + app.path());
    app.service().open(1);
    app.service().edit_title("");
    app.service().close_editor();
    testing::expect(app.service().library().entries[0].title == "Titled",
                    "an empty title never overwrites a note");
}

void test_editor_undo_redo_and_hotkeys() {
    NotesApp app;
    app.build();
    app.go("/notebook/0");
    app.ctrl('N');
    app.service().edit_title("T");
    app.service().edit_body("one ");
    app.service().edit_body("one two ");
    app.service().edit_body("one two three");
    testing::expect(app.service().current().get().body == "one two three" &&
                        app.service().info().get().can_undo,
                    "edits are recorded");
    app.ctrl('Z');
    testing::expect(app.service().current().get().body == "one two ",
                    "Ctrl+Z undoes a word: " + app.service().current().get().body);
    app.ctrl('Z');
    testing::expect(app.service().current().get().body == "one ", "and the next word");
    testing::expect(app.service().info().get().can_redo, "redo is available");
    app.ctrl('Y');
    testing::expect(app.service().current().get().body == "one two ", "Ctrl+Y redoes it");
    app.chord(static_cast<tessera::ui::KeyCode>('Z'), Modifier::Control | Modifier::Shift);
    testing::expect(app.service().current().get().body == "one two three",
                    "Ctrl+Shift+Z redoes too");
    testing::expect(app.tap_text("Undo") && app.service().current().get().body == "one two ",
                    "the Undo button undoes");
    testing::expect(app.tap_text("Redo") && app.service().current().get().body == "one two three",
                    "the Redo button redoes");
    app.service().undo();
    app.service().undo();
    app.service().undo();
    app.service().undo();
    testing::expect(app.service().current().get().title.empty() &&
                        app.service().current().get().body.empty() &&
                        !app.service().info().get().can_undo,
                    "undo walks back to the blank note and stops");
}

void test_metadata_tags_notebook_and_pin() {
    NotesApp app;
    app.build();
    seed_into(app, 14);
    app.go("/notebook/0");
    app.service().open(12); // "Ideas": notebook Ideas, tag idea, 13 words
    app.settle_frame();
    testing::expect(has_text(app.root(), "13 words") && has_text(app.root(), "idea"),
                    "the editor shows the draft and its word count: " + joined(app.root()));
    testing::expect(has_text(app.root(), "Created") && has_text(app.root(), "Updated"),
                    "created and updated labels");
    app.service().edit_tags(" Work, Plan ,work");
    testing::expect(app.service().info().get().dirty, "editing tags dirties the draft");
    app.service().commit();
    const notes::Entry* saved = notes::find_entry(app.service().library(), 12);
    testing::expect(saved != nullptr && saved->tags == "work,plan",
                    "saved tags are folded and unique");

    testing::expect(app.tap_in("actions", "Pin"), "the Pin button is tappable");
    testing::expect(app.service().current().get().pinned, "Pin pins the draft");
    app.service().commit();
    testing::expect(notes::find_entry(app.service().library(), 12)->pinned,
                    "a pinned note is saved pinned");
    testing::expect(app.tap_in("actions", "Unpin") && !app.service().current().get().pinned,
                    "Unpin unpins");

    // Move to another notebook with the notebook buttons of the editor.
    testing::expect(app.tap_in("moves", "Personal"), "a notebook button is tappable");
    testing::expect(app.service().current().get().notebook == 4, "the draft moved to Personal");
    app.service().commit();
    testing::expect(notes::find_entry(app.service().library(), 12)->notebook == 4,
                    "the move is saved");
    testing::expect(has_text(app.root(), "Personal"), "the place line names the notebook");
}

void test_markdown_preview_tab() {
    NotesApp app;
    app.build();
    seed_into(app, 14);
    app.go("/notebook/0");
    app.service().open(14); // "Groceries": a heading, bullets, bold
    app.settle_frame();
    testing::expect(find_class(app.root(), "ttf-area") != nullptr &&
                        find_class(app.root(), "preview") == nullptr,
                    "the editor starts in Write mode");
    testing::expect(app.tap_text("Preview"), "the Preview tab is tappable");
    testing::expect(find_class(app.root(), "ttf-area") == nullptr &&
                        find_class(app.root(), "preview") != nullptr,
                    "Preview swaps the area for the rendered runs");
    testing::expect(count_class(app.root(), "md-k1") == 1 &&
                        count_class(app.root(), "md-k4") == 3 &&
                        count_class(app.root(), "md-k5") == 1 &&
                        has_text(app.root(), "Green tea") && has_text(app.root(), "Shopping"),
                    "a heading, three bullets and a bold run: " + joined(app.root()));
    testing::expect(app.tap_text("Write") && find_class(app.root(), "ttf-area") != nullptr,
                    "Write returns to the area");
}

// --- the list ------------------------------------------------------------------------------------

void test_list_rows_cursor_and_open() {
    NotesApp app;
    app.build();
    seed_into(app, 14);
    app.go("/notebook/0");
    testing::expect(has_text(app.root(), "13 notes") && has_text(app.root(), "13 of 13 notes"),
                    "the list counts the live notes (one is in the trash): " + joined(app.root()));
    const std::string first = titles(app);
    testing::expect(first.rfind("Groceries,Release checklist,", 0) == 0,
                    "pinned notes come first: " + first);
    testing::expect(has_text(app.root(), "\xE2\x80\xBA"), "the cursor row shows its marker");
    app.chord(key::kArrowDown);
    testing::expect(app.service().cursor() == 1, "Down moves the cursor");
    app.chord(key::kArrowUp);
    app.chord(key::kArrowUp);
    testing::expect(app.service().cursor() == 0, "the cursor stops at the first row");
    app.chord(key::kArrowDown);
    app.chord(key::kEnter);
    testing::expect(app.service().current().get().title == "Release checklist" &&
                        app.path() == "/notebook/0/note/13",
                    "Enter opens the cursor row: " + app.path());
    testing::expect(has_text(app.root(), "No note open") == false &&
                        has_text(app.root(), "Release checklist"),
                    "the editor is in the detail pane");
    app.chord(key::kEscape);
    testing::expect(app.path() == "/notebook/0", "Escape closes the editor");
}

void test_clicking_rows() {
    NotesApp app;
    app.build();
    seed_into(app, 14);
    app.go("/notebook/0");
    const std::string third = service_titles(app)[2];
    const int third_id = app.service().rows().get()[2].id;
    testing::expect(app.click_row(2), "the rows are on screen");
    testing::expect(app.path() == "/notebook/0/note/" + std::to_string(third_id) &&
                        app.service().current().get().title == third,
                    "a click opens the row under the pointer: " +
                        app.service().current().get().title);
    app.chord(key::kEscape);
    testing::expect(app.click_row(0, true), "click on the row lead");
    testing::expect(app.service().checked().size() == 1 && app.path() == "/notebook/0",
                    "clicking the lead checks the row and opens nothing");
    testing::expect(has_text(app.root(), "[x]") && has_text(app.root(), "[\xC2\xA0]"),
                    "a checked row shows its box, the others an empty one");
}

// A click on a row must keep working while a note is open: the list stays on screen next to the
// editor, and a user moves between notes and ticks boxes without pressing Back first.
void test_rows_react_while_a_note_is_open() {
    NotesApp app;
    app.build();
    seed_into(app, 14);
    app.go("/notebook/0");
    const int second_id = app.service().rows().get()[1].id;
    const int fourth_id = app.service().rows().get()[3].id;
    testing::expect(app.click_row(1), "the rows are on screen");
    testing::expect(app.path() == "/notebook/0/note/" + std::to_string(second_id),
                    "the first click opens a note: " + app.path());
    testing::expect(app.click_row(3), "another row is clickable while a note is open");
    testing::expect(app.path() == "/notebook/0/note/" + std::to_string(fourth_id) &&
                        app.service().current().get().id == fourth_id,
                    "a second click opens that note instead: " + app.path());
    testing::expect(app.click_row(0, true), "a row lead is clickable while a note is open");
    testing::expect(app.service().checked().size() == 1,
                    "the lead checks the row while a note is open");
}

void test_multi_select_and_bulk_actions() {
    NotesApp app;
    app.build();
    seed_into(app, 14);
    app.go("/notebook/0");
    app.chord(key::kSpace);
    app.chord(key::kArrowDown);
    app.chord(key::kSpace);
    testing::expect(app.service().checked().size() == 2 && has_text(app.root(), "2 selected"),
                    "Space checks the cursor row: " + joined(app.root()));
    testing::expect(has_text(app.root(), "Move to trash") && has_text(app.root(), "Clear"),
                    "the bulk bar appears");
    app.ctrl('A');
    testing::expect(app.service().checked().size() == 13, "Ctrl+A checks every row");
    app.ctrl('A');
    testing::expect(app.service().checked().empty(), "Ctrl+A again clears them");
    app.chord(key::kSpace);
    testing::expect(app.tap_in("bulk", "Clear") && app.service().checked().empty(),
                    "Clear unchecks");

    // Pin toggles: the first two are pinned already, so pinning all of them unpins first.
    app.ctrl('A');
    testing::expect(app.tap_in("bulk", "Pin"), "the bulk Pin is tappable");
    int pinned = 0;
    for (const auto& entry : app.service().library().entries) {
        pinned += entry.pinned && !entry.trashed ? 1 : 0;
    }
    testing::expect(pinned == 13 && has_text(app.root(), "13 notes pinned"),
                    "Pin pins every checked note: " + joined(app.root()));
    testing::expect(app.tap_in("bulk", "Pin") && !app.service().library().entries[0].pinned,
                    "pinning again unpins them all");
    app.service().clear_checks();

    // Move two rows to another notebook.
    app.chord(key::kSpace);
    app.chord(key::kArrowDown);
    app.chord(key::kSpace);
    const auto checked = app.service().checked();
    testing::expect(app.tap_in("bulk", "Personal"), "a Move to button");
    for (const int id : checked) {
        testing::expect(notes::find_entry(app.service().library(), id)->notebook == 4,
                        "the checked note moved");
    }
    testing::expect(has_text(app.root(), "2 notes moved"),
                    "the status says so: " + joined(app.root()));

    // Trash the cursor row (nothing checked): Delete.
    app.chord(key::kDelete);
    testing::expect(app.service().library().entries.size() == 14 &&
                        app.service().info().get().trash == 2 &&
                        has_text(app.root(), "1 note moved to the trash"),
                    "Delete trashes the cursor row when nothing is checked: " + joined(app.root()));
    testing::expect(app.tap_in("statusbar", "Undo") && app.service().info().get().trash == 1,
                    "the status bar's Undo takes it back");
}

void test_notebooks_and_nesting() {
    NotesApp app;
    app.build();
    seed_into(app, 14);
    app.go("/notebook/0");
    testing::expect(has_text(app.root(), "Notebooks") && has_text(app.root(), "Work") &&
                        has_text(app.root(), "Plans") && has_text(app.root(), "Personal") &&
                        has_text(app.root(), "Recipes"),
                    "the sidebar lists the notebooks: " + joined(app.root()));
    testing::expect(count_class(app.root(), "tsbi-level-1") >= 2, "nested notebooks are indented");
    testing::expect(app.tap_in("sidebar", "Work"), "a notebook row is tappable");
    testing::expect(app.path() == "/notebook/2" && has_text(app.root(), "Work"),
                    "the notebook route: " + app.path());
    testing::expect(has_text(app.root(), "No note open"),
                    "the nested index route shows the placeholder");
    const std::vector<std::string> work = service_titles(app);
    testing::expect(work.size() == 3 && work[0] == "Release checklist",
                    "the list shows the notebook and the ones below it: " + titles(app));
    app.chord(key::kEnter);
    testing::expect(app.path().rfind("/notebook/2/note/", 0) == 0 &&
                        has_text(app.root(), "Work / Plans"),
                    "a note opens on the nested route under its notebook: " + app.path());

    // A new notebook is created inside the open one.
    app.service().close_editor();
    app.settle_frame();
    const Node* field = find_class(app.root(), "side-input");
    testing::expect(field != nullptr && app.type_into(field, "Archive"), "type a notebook name");
    testing::expect(app.tap_in("side-add", "+"), "the add button is tappable");
    testing::expect(has_text(app.root(), "Notebook added") && has_text(app.root(), "Archive"),
                    "the notebook is added: " + joined(app.root()));
    const auto archive = std::find_if(
        app.service().library().notebooks.begin(), app.service().library().notebooks.end(),
        [](const notes::Notebook& nb) { return nb.name == "Archive"; });
    testing::expect(archive != app.service().library().notebooks.end() && archive->parent == 2,
                    "a notebook created inside Work is its child");
    const int archive_id = archive->id;
    testing::expect(find_class(app.root(), "side-input") != nullptr &&
                        app.service().info().get().new_name.empty(),
                    "the name field is cleared");

    // Deleting a notebook asks first; its notes go up a level.
    app.go("/notebook/" + std::to_string(archive_id));
    testing::expect(has_text(app.root(), "Delete notebook"), "an inner notebook can be deleted");
    testing::expect(app.tap_in("sidebar", "Delete notebook"), "the delete button is tappable");
    app.settle_overlay();
    testing::expect(
        has_text(app.root(), "Please confirm") &&
            find_role(app.root(), "alertdialog", "Please confirm") != nullptr &&
            has_text(app.root(), "Delete this notebook? Its notes move to the parent notebook."),
        "a modal AlertDialog confirmation appears: " + joined(app.root()));
    testing::expect(app.tap_text("Cancel"), "Cancel in the dialog is tappable");
    app.settle_overlay();
    testing::expect(!has_text(app.root(), "Please confirm") &&
                        notes::find_notebook(app.service().library(), archive_id) != nullptr,
                    "Cancel keeps it");
    testing::expect(app.tap_in("sidebar", "Delete notebook"),
                    "the delete button is tappable again");
    app.settle_overlay();
    testing::expect(app.tap_text("Yes, continue"), "the acknowledge button is tappable");
    app.settle_overlay();
    testing::expect(notes::find_notebook(app.service().library(), archive_id) == nullptr &&
                        app.path() == "/notebook/0",
                    "confirming deletes it and returns to All notes");
}

void test_search_with_highlights() {
    NotesApp app;
    app.build();
    seed_into(app, 14);
    app.go("/notebook/0");
    app.ctrl('F');
    const Node* field = find_class(app.root(), "search");
    testing::expect(field != nullptr && app.type_into(field, "pasta"), "type in the search field");
    testing::expect(app.path() == "/search" && has_text(app.root(), "Results for"),
                    "searching opens the results route: " + app.path());
    testing::expect(app.service().rows().get().size() == 1 &&
                        app.service().rows().get()[0].thit == "Pasta",
                    "the row carries the highlighted piece of the title");
    testing::expect(has_text(app.root(), "Pasta") && count_class(app.root(), "hl") >= 1 &&
                        has_text(app.root(), " night"),
                    "the match is printed in its own highlighted text: " + joined(app.root()));
    testing::expect(has_text(app.root(), "Pick a result to open it."),
                    "the detail pane says what to do");

    // A body match highlights in the snippet.
    app.service().search("tomatoes");
    app.settle_frame();
    app.sync_rows();
    testing::expect(app.service().rows().get().size() == 1 &&
                        app.service().rows().get()[0].hit == "Tomatoes" &&
                        has_text(app.root(), "Tomatoes"),
                    "a body match is highlighted in the snippet");
    app.service().search("zzzz");
    app.settle_frame();
    testing::expect(has_text(app.root(), "No notes match your search."), "no results say so");

    // Opening a result goes to the note's notebook; Back returns to the results.
    app.service().search("pasta");
    app.sync_rows();
    // The focus is in the search field, where a plain Enter or arrow key belongs to the field (a
    // controlled field has no Enter-submits event yet); Ctrl+Enter opens the cursor result.
    app.chord(key::kEnter, Modifier::Control);
    testing::expect(app.path().find("/note/") != std::string::npos &&
                        app.service().current().get().title == "Pasta night",
                    "Ctrl+Enter in the field opens a result: " + app.path());
    app.service().close_editor();
    testing::expect(app.path() == "/search", "Back returns to the results");
    app.chord(key::kEscape);
    testing::expect(app.path() == "/notebook/0" && app.service().info().get().query.empty(),
                    "Escape clears the search and returns");
}

void test_trash_restore_and_purge() {
    NotesApp app;
    app.build();
    seed_into(app, 14);
    app.go("/trash");
    testing::expect(has_text(app.root(), "Trash") && has_text(app.root(), "1 note") &&
                        has_text(app.root(), "Restore") && has_text(app.root(), "Delete for good"),
                    "the trash view: " + joined(app.root()));
    testing::expect(
        has_text(app.root(), "A note in the trash is read only. Restore it to edit it."),
        "the detail pane previews the note read only");
    testing::expect(app.click_row(0) && app.path() == "/trash",
                    "a click selects in the trash and opens nothing");
    testing::expect(app.tap_in("listpane", "Restore") && app.service().info().get().trash == 0 &&
                        has_text(app.root(), "1 note restored") &&
                        has_text(app.root(), "The trash is empty."),
                    "Restore brings the note back: " + joined(app.root()));

    app.service().load(notes::seed_library(30));
    app.go("/trash");
    const int in_trash = app.service().info().get().trash;
    testing::expect(in_trash == 2, "the larger seed has two notes in the trash");
    app.chord(key::kDelete);
    app.settle_overlay();
    testing::expect(has_text(app.root(), "Delete the selected notes for good?") &&
                        find_role(app.root(), "alertdialog", "Please confirm") != nullptr,
                    "Delete asks first in the trash: " + joined(app.root()));
    app.chord(key::kEscape);
    app.settle_overlay();
    testing::expect(!has_text(app.root(), "Please confirm") &&
                        app.service().info().get().trash == in_trash,
                    "Escape cancels the confirmation");
    testing::expect(app.tap_in("listpane", "Empty trash"), "Empty trash is tappable");
    app.settle_overlay();
    testing::expect(has_text(app.root(), "Delete all 2 notes in the trash for good?"),
                    "it asks how many: " + joined(app.root()));
    testing::expect(app.tap_text("Yes, continue"), "the acknowledge button is tappable");
    app.settle_overlay();
    testing::expect(app.service().info().get().trash == 0 &&
                        app.service().library().entries.size() == 28 &&
                        has_text(app.root(), "2 notes deleted"),
                    "confirming deletes them for good: " + joined(app.root()));
}

} // namespace

int main() {
    test_first_launch_shows_a_hint();
    test_new_note_flow();
    test_empty_title_is_not_saved_and_back_autosaves();
    test_editor_undo_redo_and_hotkeys();
    test_metadata_tags_notebook_and_pin();
    test_markdown_preview_tab();
    test_list_rows_cursor_and_open();
    test_clicking_rows();
    test_rows_react_while_a_note_is_open();
    test_multi_select_and_bulk_actions();
    test_notebooks_and_nesting();
    test_search_with_highlights();
    test_trash_restore_and_purge();
    return testing::failures();
}
