// SPDX-License-Identifier: MIT

#include "notes_service.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace notes {
namespace {

bool starts_with(const std::string& text, const char* prefix) { return text.rfind(prefix, 0) == 0; }

} // namespace

NotesService::NotesService(tessera::ui::UpdateScheduler& scheduler,
                           tessera::appfw::RouterService& router, std::function<std::string()> now)
    : router_(&router), now_(std::move(now)), rows_(scheduler, {}), folders_(scheduler, {}),
      tags_(scheduler, {}), blocks_(scheduler, {}), current_(scheduler, {}), info_(scheduler, {}),
      shown_(scheduler, 0), total_(scheduler, 0), checked_count_(scheduler, 0),
      trash_(scheduler, 0), words_(scheduler, 0), chars_(scheduler, 0), status_n_obs_(scheduler, 0),
      more_(scheduler, 0) {
    route_subscription_ = router.pathname().subscribe(&NotesService::on_route, this);
    filter_.sort = Sort::Updated;
    rebuild();
}

NotesService::~NotesService() = default;

void NotesService::on_route(void* self, const std::string&) {
    static_cast<NotesService*>(self)->sync_route();
}

// The route decides the view: /notebook/<id>[/note/<n>] is a notebook (id 0: all notes), /trash,
// /search and /settings the others. A change of notebook or view drops the cursor and the checks.
// The router publishes its location at the next frame boundary, so a navigation the service starts
// itself (go) is applied at once and the later publish finds nothing new; a change that comes from
// elsewhere (a NavLink) is applied when it is published.
void NotesService::sync_route() {
    const std::string& path = router_->pathname().get();
    if (path == observed_) {
        return;
    }
    observed_ = path;
    if (path != route_) {
        apply_path(path);
    }
}

void NotesService::apply_path(const std::string& path) {
    const bool was_editing = editing();
    route_ = path;
    View view = View::Notebook;
    int notebook = filter_.notebook;
    if (path == "/trash") {
        view = View::Trash;
    } else if (path == "/search") {
        view = View::Search;
    } else if (path == "/settings") {
        view = View::Settings;
    } else if (starts_with(path, "/notebook/")) {
        notebook = std::atoi(path.c_str() + 10);
    }
    if (view != view_ || notebook != filter_.notebook) {
        cursor_ = 0;
        checked_.clear();
        confirm_.clear();
    }
    // A search ends when the user goes anywhere but to a note opened from its results.
    if (view != View::Search && !editing()) {
        query_.clear();
    }
    view_ = view;
    filter_.notebook = notebook;
    filter_.trashed = view == View::Trash;
    if (editing() && !was_editing && draft_.id == 0 && draft_.title.empty() &&
        draft_.body.empty()) {
        // A deep link to /note/0 with no draft: a blank note in the open notebook.
        load_draft(Entry{});
    }
    rebuild();
}

void NotesService::go(const std::string& path, bool replace) {
    if (replace) {
        router_->replace(path);
    } else {
        router_->push(path);
    }
    apply_path(path);
}

bool NotesService::editing() const { return route_.find("/note/") != std::string::npos; }

void NotesService::rebuild() {
    build_rows();
    build_sidebar();
    build_preview();
    publish_info();
}

void NotesService::load(Library library) {
    lib_ = std::move(library);
    if (find_notebook(lib_, kInbox) == nullptr) {
        lib_.notebooks.insert(lib_.notebooks.begin(), Notebook{kInbox, "Inbox", 0});
    }
    if (find_notebook(lib_, default_notebook_) == nullptr) {
        default_notebook_ = kInbox;
    }
    rebuild();
}

void NotesService::changed() {
    if (on_change_) {
        save_phase_ = "saving";
        on_change_();
    } else {
        save_phase_ = "saved";
    }
}

void NotesService::prefs_changed() {
    if (on_prefs_) {
        on_prefs_();
    }
}

void NotesService::set_status(std::string code, int n) {
    status_ = std::move(code);
    status_n_ = n;
}

void NotesService::dismiss_status() {
    status_.clear();
    publish_info();
}

void NotesService::set_save_phase(std::string phase) {
    save_phase_ = std::move(phase);
    publish_info();
}

ServicePrefs NotesService::prefs() const {
    return ServicePrefs{default_notebook_, std::string(sort_name(filter_.sort)),
                        filter_.pinned_only};
}

void NotesService::apply_prefs(const ServicePrefs& prefs) {
    default_notebook_ =
        find_notebook(lib_, prefs.default_notebook) != nullptr ? prefs.default_notebook : kInbox;
    filter_.sort = parse_sort(prefs.sort);
    filter_.pinned_only = prefs.pinned_only;
    rebuild();
}

// --- navigation and filters --------------------------------------------------------------------

void NotesService::show_all() {
    menu_ = false;
    go("/notebook/0");
}

void NotesService::open_notebook(int index) {
    sync_route();
    if (index < 0 || index >= static_cast<int>(folder_order_.size())) {
        return;
    }
    menu_ = false;
    go("/notebook/" + std::to_string(folder_order_[static_cast<std::size_t>(index)].id));
}

void NotesService::toggle_tag(int index) {
    sync_route();
    const std::vector<TagItem>& tags = tags_.get();
    if (index < 0 || index >= static_cast<int>(tags.size())) {
        return;
    }
    const std::string& name = tags[static_cast<std::size_t>(index)].name;
    filter_.tag = filter_.tag == name ? std::string() : name;
    cursor_ = 0;
    checked_.clear();
    rebuild();
    if (view_ != View::Notebook) {
        go("/notebook/" + std::to_string(filter_.notebook));
    }
}

void NotesService::name_changed(const std::string& text) {
    new_notebook_ = text;
    publish_info();
}

// Delete means "get rid of what I am looking at": the open note, the checked rows (or the cursor
// row), or in the trash, for good (after the confirmation).
void NotesService::delete_key() {
    sync_route();
    if (editing()) {
        trash_current();
    } else if (view_ == View::Notebook || view_ == View::Search) {
        bulk_trash();
    } else if (view_ == View::Trash) {
        ask("purge");
    }
}

// Escape backs out of the innermost thing: a confirmation, the open note, the search, the checks,
// the menu.
void NotesService::escape_key() {
    sync_route();
    if (!confirm_.empty()) {
        cancel();
    } else if (editing()) {
        close_editor();
    } else if (view_ == View::Search) {
        search("");
    } else if (!checked_.empty()) {
        clear_checks();
    } else if (menu_) {
        toggle_menu();
    }
}

void NotesService::clear_tag() {
    sync_route();
    filter_.tag.clear();
    cursor_ = 0;
    rebuild();
}

void NotesService::sort_by(const std::string& mode) {
    sync_route();
    filter_.sort = parse_sort(mode);
    rebuild();
    prefs_changed();
}

void NotesService::toggle_pinned_filter() {
    sync_route();
    filter_.pinned_only = !filter_.pinned_only;
    cursor_ = 0;
    rebuild();
    prefs_changed();
}

void NotesService::toggle_menu() {
    menu_ = !menu_;
    publish_info();
}

// --- search ------------------------------------------------------------------------------------

void NotesService::search(const std::string& query) {
    sync_route();
    query_ = query;
    cursor_ = 0;
    checked_.clear();
    if (!query_.empty() && view_ != View::Search) {
        before_search_ = route_.empty() ? "/notebook/0" : route_;
        if (editing()) {
            autosave_before_leaving();
        }
        go("/search");
        return;
    }
    if (query_.empty() && view_ == View::Search) {
        go(before_search_.find("/note/") == std::string::npos ? before_search_ : "/notebook/0");
        return;
    }
    rebuild();
}

// --- the list ----------------------------------------------------------------------------------

void NotesService::move(int delta) {
    sync_route();
    if ((view_ != View::Notebook && view_ != View::Search && view_ != View::Trash) ||
        ids_.empty() || editing()) {
        return;
    }
    cursor_ = std::clamp(cursor_ + delta, 0, static_cast<int>(ids_.size()) - 1);
    rebuild();
}

void NotesService::open_selected() {
    sync_route();
    if (view_ == View::Trash || view_ == View::Settings || ids_.empty() || editing()) {
        return;
    }
    open(ids_[static_cast<std::size_t>(cursor_)]);
}

void NotesService::toggle_check() {
    sync_route();
    if (ids_.empty() || editing() || view_ == View::Settings) {
        return;
    }
    const int id = ids_[static_cast<std::size_t>(cursor_)];
    if (!checked_.erase(id)) {
        checked_.insert(id);
    }
    rebuild();
}

void NotesService::check_all() {
    sync_route();
    if (editing() || view_ == View::Settings) {
        return;
    }
    if (checked_.size() == ids_.size()) {
        checked_.clear();
    } else {
        checked_.insert(ids_.begin(), ids_.end());
    }
    rebuild();
}

void NotesService::clear_checks() {
    sync_route();
    checked_.clear();
    confirm_.clear();
    rebuild();
}

void NotesService::pick_id(int id) {
    const auto found = std::find(ids_.begin(), ids_.end(), id);
    if (found != ids_.end()) {
        pick_row(static_cast<int>(found - ids_.begin()), false);
    }
}

void NotesService::check_id(int id) {
    const auto found = std::find(ids_.begin(), ids_.end(), id);
    if (found != ids_.end()) {
        pick_row(static_cast<int>(found - ids_.begin()), true);
    }
}

void NotesService::pick_row(int row, bool ctrl) {
    sync_route();
    // A note may be open: the list stays beside the editor, and open() saves the current draft
    // before it switches.
    if (row < 0 || row >= static_cast<int>(ids_.size())) {
        return;
    }
    cursor_ = row;
    if (ctrl) {
        const int id = ids_[static_cast<std::size_t>(row)];
        if (!checked_.erase(id)) {
            checked_.insert(id);
        }
        rebuild();
    } else if (view_ == View::Trash) {
        rebuild();
    } else {
        open(ids_[static_cast<std::size_t>(row)]);
    }
}

} // namespace notes
