// SPDX-License-Identifier: MIT
//
// Bulk actions on the list, the trash, notebooks, the two-step confirmation and import/export.

#include "notes_service.hpp"
#include "transfer.hpp"

#include <algorithm>
#include <utility>

namespace notes {

// The checked rows, or the cursor row when nothing is checked.
std::vector<int> NotesService::targets() const {
    if (!checked_.empty()) {
        return {checked_.begin(), checked_.end()};
    }
    if (ids_.empty() || editing()) {
        return {};
    }
    return {ids_[static_cast<std::size_t>(cursor_)]};
}

void NotesService::bulk_pin() {
    sync_route();
    const std::vector<int> ids = targets();
    if (ids.empty() || view_ == View::Trash) {
        return;
    }
    const bool all_pinned = std::all_of(ids.begin(), ids.end(),
                                        [this](int id) { return find_entry(lib_, id)->pinned; });
    for (const int id : ids) {
        find_entry(lib_, id)->pinned = !all_pinned;
    }
    set_status(all_pinned ? "unpinned" : "pinned", static_cast<int>(ids.size()));
    changed();
    rebuild();
}

void NotesService::bulk_trash() {
    sync_route();
    const std::vector<int> ids = targets();
    if (ids.empty() || view_ == View::Trash) {
        return;
    }
    for (const int id : ids) {
        find_entry(lib_, id)->trashed = true;
    }
    last_trashed_ = ids;
    checked_.clear();
    set_status("trashed", static_cast<int>(ids.size()));
    changed();
    rebuild();
}

void NotesService::bulk_move(int folder_index) {
    sync_route();
    const std::vector<int> ids = targets();
    if (ids.empty() || view_ == View::Trash || folder_index < 0 ||
        folder_index >= static_cast<int>(folder_order_.size())) {
        return;
    }
    const int notebook = folder_order_[static_cast<std::size_t>(folder_index)].id;
    for (const int id : ids) {
        find_entry(lib_, id)->notebook = notebook;
    }
    checked_.clear();
    set_status("moved", static_cast<int>(ids.size()));
    changed();
    rebuild();
}

void NotesService::restore() {
    sync_route();
    const std::vector<int> ids = targets();
    if (ids.empty() || view_ != View::Trash) {
        return;
    }
    for (const int id : ids) {
        Entry* entry = find_entry(lib_, id);
        entry->trashed = false;
        if (find_notebook(lib_, entry->notebook) == nullptr) {
            entry->notebook = kInbox;
        }
    }
    checked_.clear();
    set_status("restored", static_cast<int>(ids.size()));
    changed();
    rebuild();
}

void NotesService::undo_trash() {
    sync_route();
    int restored = 0;
    for (const int id : last_trashed_) {
        if (Entry* entry = find_entry(lib_, id); entry != nullptr && entry->trashed) {
            entry->trashed = false;
            ++restored;
        }
    }
    last_trashed_.clear();
    if (restored > 0) {
        set_status("restored", restored);
        changed();
    }
    rebuild();
}

// Destructive actions take two steps: ask() sets the pending confirmation that ListPane shows in a
// modal AlertDialog (`open` follows the pending code; its buttons call confirm()/cancel()),
// confirm() carries it out. A host dismissal (Escape) counts as Cancel.
void NotesService::ask(const std::string& what) {
    sync_route();
    const bool known =
        (what == "empty_trash" && view_ == View::Trash &&
         std::any_of(lib_.entries.begin(), lib_.entries.end(),
                     [](const Entry& e) { return e.trashed; })) ||
        (what == "purge" && view_ == View::Trash && !targets().empty()) ||
        (what == "delete_notebook" && view_ == View::Notebook && filter_.notebook > kInbox);
    confirm_ = known ? what : std::string();
    publish_info();
}

void NotesService::cancel() {
    confirm_.clear();
    publish_info();
}

void NotesService::confirm() {
    sync_route();
    const std::string what = std::move(confirm_);
    confirm_.clear();
    if (what == "empty_trash" || what == "purge") {
        std::vector<int> ids;
        if (what == "purge") {
            ids = targets();
        } else {
            for (const Entry& entry : lib_.entries) {
                if (entry.trashed) {
                    ids.push_back(entry.id);
                }
            }
        }
        std::erase_if(lib_.entries, [&ids](const Entry& entry) {
            return entry.trashed && std::find(ids.begin(), ids.end(), entry.id) != ids.end();
        });
        checked_.clear();
        last_trashed_.clear();
        set_status("deleted", static_cast<int>(ids.size()));
        changed();
    } else if (what == "delete_notebook") {
        const int id = filter_.notebook;
        const Notebook* doomed = find_notebook(lib_, id);
        if (doomed != nullptr && id > kInbox) {
            const int parent = doomed->parent;
            int moved = 0;
            for (Entry& entry : lib_.entries) {
                if (entry.notebook == id) {
                    entry.notebook = parent != 0 ? parent : kInbox;
                    ++moved;
                }
            }
            for (Notebook& nb : lib_.notebooks) {
                if (nb.parent == id) {
                    nb.parent = parent;
                }
            }
            std::erase_if(lib_.notebooks, [id](const Notebook& nb) { return nb.id == id; });
            if (default_notebook_ == id) {
                default_notebook_ = kInbox;
                prefs_changed();
            }
            set_status("notebook_deleted", moved);
            changed();
            go("/notebook/0");
        }
    }
    rebuild();
}

// A notebook named in the sidebar field: top level from "All notes", inside the open notebook
// otherwise.
void NotesService::add_notebook() {
    sync_route();
    std::string name = new_notebook_;
    while (!name.empty() && name.back() == ' ') {
        name.pop_back();
    }
    while (!name.empty() && name.front() == ' ') {
        name.erase(name.begin());
    }
    if (name.empty() || name.size() > 40) {
        return;
    }
    const bool nested = view_ == View::Notebook && filter_.notebook != kAllNotes &&
                        depth_of(lib_, filter_.notebook) < 2;
    const int id = next_notebook_id(lib_);
    lib_.notebooks.push_back(Notebook{id, name, nested ? filter_.notebook : 0});
    new_notebook_.clear();
    set_status("notebook_added", 1);
    changed();
    rebuild();
}

void NotesService::set_default_notebook(int folder_index) {
    sync_route();
    if (folder_index < 0 || folder_index >= static_cast<int>(folder_order_.size())) {
        return;
    }
    default_notebook_ = folder_order_[static_cast<std::size_t>(folder_index)].id;
    prefs_changed();
    rebuild();
}

void NotesService::export_notes() {
    sync_route();
    if (!on_export_) {
        return;
    }
    set_status("exporting");
    publish_info();
    on_export_(library_to_json(lib_));
}

void NotesService::report_export(bool ok) {
    set_status(ok ? "exported" : "export_failed", static_cast<int>(lib_.entries.size()));
    publish_info();
}

void NotesService::import_notes() {
    sync_route();
    if (!on_import_) {
        return;
    }
    set_status("importing");
    publish_info();
    on_import_();
}

void NotesService::report_import(const std::string& json_or_error, bool ok) {
    if (!ok) {
        set_status("import_failed");
        publish_info();
        return;
    }
    const auto parsed = library_from_json(json_or_error);
    if (!parsed) {
        set_status("import_failed");
        publish_info();
        return;
    }
    const ImportReport report = merge_library(lib_, *parsed);
    set_status("imported", report.notes);
    changed();
    rebuild();
}

} // namespace notes
