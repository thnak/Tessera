// SPDX-License-Identifier: MIT
//
// The draft: opening a note, the edits (with their undo history), saving, trashing and leaving.

#include "notes_service.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace notes {

Snapshot NotesService::snapshot() const { return Snapshot{draft_.title, draft_.body, draft_.tags}; }

void NotesService::apply_snapshot(const Snapshot& state) {
    draft_.title = state.title;
    draft_.body = state.body;
    draft_.tags = state.tags;
}

// The draft differs from the stored note (or is a new note with something in it).
bool NotesService::dirty() const {
    if (!editing()) {
        return false;
    }
    if (draft_.id == 0) {
        return !draft_.title.empty() || !draft_.body.empty() || !draft_.tags.empty();
    }
    return draft_.title != baseline_.title || draft_.body != baseline_.body ||
           normalize_tags(draft_.tags) != baseline_.tags || draft_.notebook != baseline_.notebook ||
           draft_.pinned != baseline_.pinned;
}

void NotesService::load_draft(const Entry& entry) {
    draft_ = Note{};
    draft_.id = entry.id;
    draft_.title = entry.title;
    draft_.body = entry.body;
    draft_.notebook = entry.id == 0 ? default_notebook_ : entry.notebook;
    draft_.tags = entry.tags;
    draft_.pinned = entry.pinned;
    draft_.created = entry.created;
    draft_.updated = entry.updated;
    baseline_ = entry;
    baseline_.notebook = draft_.notebook;
    history_.reset();
}

void NotesService::touch_draft(Note draft) {
    draft_ = std::move(draft);
    rebuild();
}

void NotesService::open(int id) {
    sync_route();
    if (editing() && draft_.id != id) {
        autosave_before_leaving();
    }
    int scope = filter_.notebook;
    if (id != 0) {
        const Entry* entry = find_entry(lib_, id);
        if (entry == nullptr || entry->trashed) {
            return;
        }
        load_draft(*entry);
    } else {
        Entry blank;
        blank.notebook = scope != kAllNotes ? scope : default_notebook_;
        load_draft(blank);
        draft_.notebook = blank.notebook;
        baseline_.notebook = blank.notebook;
    }
    if (view_ == View::Search || view_ == View::Trash) {
        scope = draft_.notebook;
    }
    menu_ = false;
    const std::string path = "/notebook/" + std::to_string(scope) + "/note/" + std::to_string(id);
    if (editing()) { // opening another note from the list: Back still returns to the list
        go(path, true);
        return;
    }
    return_to_ = route_.empty() ? "/notebook/0" : route_;
    go(path);
}

void NotesService::new_note() {
    sync_route();
    if (view_ == View::Settings) {
        return;
    }
    open(0);
}

void NotesService::edit_title(const std::string& text) {
    sync_route();
    if (!editing() || text == draft_.title) {
        return;
    }
    history_.record(snapshot(), Field::Title, text);
    draft_.title = text;
    rebuild();
}

void NotesService::edit_body(const std::string& text) {
    sync_route();
    if (!editing() || text == draft_.body) {
        return;
    }
    history_.record(snapshot(), Field::Body, text);
    draft_.body = text;
    rebuild();
}

void NotesService::edit_tags(const std::string& text) {
    sync_route();
    if (!editing() || text == draft_.tags) {
        return;
    }
    history_.record(snapshot(), Field::Tags, text);
    draft_.tags = text;
    rebuild();
}

void NotesService::undo() {
    sync_route();
    if (!editing()) {
        return;
    }
    if (const auto back = history_.undo(snapshot())) {
        apply_snapshot(*back);
        rebuild();
    }
}

void NotesService::redo() {
    sync_route();
    if (!editing()) {
        return;
    }
    if (const auto forward = history_.redo(snapshot())) {
        apply_snapshot(*forward);
        rebuild();
    }
}

void NotesService::toggle_pin_current() {
    sync_route();
    if (!editing()) {
        return;
    }
    Note draft = draft_;
    draft.pinned = !draft.pinned;
    touch_draft(std::move(draft));
}

void NotesService::move_current(int folder_index) {
    sync_route();
    if (!editing() || folder_index < 0 || folder_index >= static_cast<int>(folder_order_.size())) {
        return;
    }
    Note draft = draft_;
    draft.notebook = folder_order_[static_cast<std::size_t>(folder_index)].id;
    touch_draft(std::move(draft));
}

// Writes the draft into the library. A new note gets its id and creation time here; nothing is
// written for an empty title (the editor shows why).
void NotesService::commit() {
    sync_route();
    if (!editing() || draft_.title.empty()) {
        return;
    }
    const std::string stamp = now_();
    Entry entry;
    entry.title = draft_.title;
    entry.body = draft_.body;
    entry.notebook = draft_.notebook;
    entry.tags = normalize_tags(draft_.tags);
    entry.pinned = draft_.pinned;
    entry.updated = stamp;
    if (draft_.id == 0) {
        entry.id = next_entry_id(lib_);
        entry.created = stamp;
        lib_.entries.push_back(entry);
    } else {
        Entry* stored = find_entry(lib_, draft_.id);
        if (stored == nullptr) {
            return;
        }
        entry.id = stored->id;
        entry.created = stored->created;
        entry.trashed = stored->trashed;
        *stored = entry;
    }
    const bool created = draft_.id == 0;
    draft_.id = entry.id;
    draft_.tags = entry.tags;
    draft_.created = entry.created;
    draft_.updated = entry.updated;
    baseline_ = entry;
    set_status("saved_note");
    changed();
    if (created) {
        // The route names the note now, so a reload or Back lands on the saved one.
        go("/notebook/" + std::to_string(filter_.notebook) + "/note/" + std::to_string(entry.id),
           true);
    }
    rebuild();
}

void NotesService::autosave_before_leaving() {
    if (dirty() && !draft_.title.empty()) {
        commit();
    }
}

// Back to where the note was opened from (a notebook, or the search results).
void NotesService::leave_editor() {
    go(return_to_.find("/note/") == std::string::npos
           ? return_to_
           : "/notebook/" + std::to_string(filter_.notebook),
       true);
}

void NotesService::close_editor() {
    sync_route();
    if (!editing()) {
        return;
    }
    autosave_before_leaving();
    draft_ = Note{};
    leave_editor();
}

void NotesService::trash_current() {
    sync_route();
    if (!editing()) {
        return;
    }
    const int id = draft_.id;
    draft_ = Note{};
    if (id != 0) {
        if (Entry* entry = find_entry(lib_, id)) {
            entry->trashed = true;
            last_trashed_ = {id};
            set_status("trashed", 1);
            changed();
        }
    }
    leave_editor();
    rebuild();
}

} // namespace notes
