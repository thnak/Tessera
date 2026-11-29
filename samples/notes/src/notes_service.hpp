// SPDX-License-Identifier: MIT
//
// The notes service the UI reads and drives (ui/services.json, `tessera.sample.notes`). It is plain
// C++ over appfw observables with no window, no file and no clock of its own: persistence
// (persistence.hpp) hooks the change callbacks, the timestamp comes from the `now` function the
// composition root passes, and the location comes from the RouterService, so a TestApp test is
// deterministic.
//
// What it owns: the library (model.hpp), the view of it the route selects (a notebook, the trash or
// the search results), the cursor and the checked rows of the list, and the draft of the note being
// edited with its undo history. The TSX screens hold no state: they read the observables below and
// call the manifest methods; the native handlers (`search`, `edit_*`, `pick_row`) are what a
// service call cannot do from TSX (it cannot take an event payload, #1221).
//
// The class is split by responsibility: this file and notes_service.cpp (views and navigation),
// notes_editor.cpp (the draft), notes_actions.cpp (bulk actions, trash, notebooks, transfer).
#pragma once

#include "history.hpp"
#include "model.hpp"
#include "notes_types.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/router_service.hpp"
#include "tessera/appfw/service_id.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <functional>
#include <set>
#include <string>
#include <vector>

namespace notes {

using Note = gen::Note;
using Row = gen::Row;
using Folder = gen::Folder;
using TagItem = gen::TagItem;
using Block = gen::Block;
using Info = gen::Info;

// The settings the service owns (the store holds the rest); persisted with the store's.
struct ServicePrefs {
    int default_notebook = kInbox;
    std::string sort = "updated";
    bool pinned_only = false;

    [[nodiscard]] bool operator==(const ServicePrefs&) const = default;
};

// A generated VirtualList takes at most 4096 items (kMaxGeneratedVirtualGeometryItems; a larger
// source is refused), so a view shows its first 4096 rows and says how many more there are.
inline constexpr std::size_t kMaxRows = 4096;

class NotesService {
  public:
    static constexpr tessera::appfw::ServiceId kServiceId =
        tessera::appfw::service_id("tessera.sample.notes");

    NotesService(tessera::ui::UpdateScheduler& scheduler, tessera::appfw::RouterService& router,
                 std::function<std::string()> now);
    ~NotesService();
    NotesService(const NotesService&) = delete;
    NotesService& operator=(const NotesService&) = delete;

    // --- the manifest surface: what TSX may call ----------------------------------------------
    // Navigation and filters. A folder is addressed by its index in `folders`: a list row's click
    // handler can capture the loop index, not a field of the loop item.
    void show_all();
    void open_notebook(int index);
    void toggle_tag(int index);
    void clear_tag();
    void sort_by(const std::string& mode);
    void toggle_pinned_filter();
    void toggle_menu();
    void dismiss_status();
    // The list: cursor, checks and the open note.
    void move(int delta);
    void open_selected();
    void toggle_check();
    void check_all();
    void clear_checks();
    // Bulk actions on the checked rows (the cursor row when none is checked).
    void bulk_pin();
    void bulk_trash();
    void bulk_move(int folder_index);
    void restore();
    void undo_trash();
    // Two-step confirmation: ask("empty_trash" | "purge" | "delete_notebook"), then confirm/cancel.
    void ask(const std::string& what);
    void confirm();
    void cancel();
    void add_notebook();
    // The editor.
    void new_note();
    void commit();
    void close_editor();
    void trash_current();
    void toggle_pin_current();
    void move_current(int folder_index);
    void undo();
    void redo();
    // Settings and transfer.
    void set_default_notebook(int folder_index);
    void export_notes();
    void import_notes();

    // --- native handlers and the app side ------------------------------------------------------
    void search(const std::string& query);
    void edit_title(const std::string& text);
    void edit_body(const std::string& text);
    void edit_tags(const std::string& text);
    void name_changed(const std::string& text);
    void delete_key();
    void escape_key();
    // A click on row `row` of the list (ctrl: toggle its check instead of opening it).
    void pick_row(int row, bool ctrl);
    void pick_id(int id);  // a ListRow click: open it (or select it in the trash)
    void check_id(int id); // a click on the row lead: toggle its check box
    // Opens a note by id (the note`s own notebook becomes the scope); 0 starts a new note.
    void open(int id);

    // The manifest observables.
    [[nodiscard]] tessera::appfw::Observable<std::vector<Row>>& rows() noexcept { return rows_; }
    [[nodiscard]] tessera::appfw::Observable<std::vector<Folder>>& folders() noexcept {
        return folders_;
    }
    [[nodiscard]] tessera::appfw::Observable<std::vector<TagItem>>& tags() noexcept {
        return tags_;
    }
    [[nodiscard]] tessera::appfw::Observable<std::vector<Block>>& blocks() noexcept {
        return blocks_;
    }
    [[nodiscard]] tessera::appfw::Observable<Note>& current() noexcept { return current_; }
    [[nodiscard]] tessera::appfw::Observable<Info>& info() noexcept { return info_; }
    // The counters the chrome prints through t(): a message argument cannot read a field of a
    // record observable yet (emit_message gets no record table), so each is an observable of its
    // own.
    [[nodiscard]] tessera::appfw::Observable<int>& shown() noexcept { return shown_; }
    [[nodiscard]] tessera::appfw::Observable<int>& total() noexcept { return total_; }
    [[nodiscard]] tessera::appfw::Observable<int>& checked_count() noexcept {
        return checked_count_;
    }
    [[nodiscard]] tessera::appfw::Observable<int>& trash() noexcept { return trash_; }
    [[nodiscard]] tessera::appfw::Observable<int>& words() noexcept { return words_; }
    [[nodiscard]] tessera::appfw::Observable<int>& chars() noexcept { return chars_; }
    [[nodiscard]] tessera::appfw::Observable<int>& more() noexcept { return more_; }
    [[nodiscard]] tessera::appfw::Observable<int>& status_n() noexcept { return status_n_obs_; }

    // The library, replaced wholesale when a load completes, and what persistence hooks.
    [[nodiscard]] const Library& library() const noexcept { return lib_; }
    void load(Library library);
    void set_on_change(std::function<void()> on_change) { on_change_ = std::move(on_change); }
    void set_on_prefs(std::function<void()> on_prefs) { on_prefs_ = std::move(on_prefs); }
    // Called with the JSON of an export / when an import is asked for (persistence does the I/O).
    void set_transfer(std::function<void(std::string)> on_export, std::function<void()> on_import) {
        on_export_ = std::move(on_export);
        on_import_ = std::move(on_import);
    }
    void report_export(bool ok);
    void report_import(const std::string& json_or_error, bool ok);
    // "saved" | "saving" | "error": the state of the last write, set by persistence.
    void set_save_phase(std::string phase);
    [[nodiscard]] ServicePrefs prefs() const;
    void apply_prefs(const ServicePrefs& prefs);
    // The row index a click at `y` (list-local, scroll included) lands on; -1 outside the rows.
    [[nodiscard]] int cursor() const noexcept { return cursor_; }
    [[nodiscard]] const std::vector<int>& visible_ids() const noexcept { return ids_; }
    [[nodiscard]] const std::set<int>& checked() const noexcept { return checked_; }
    // Pulls the route into the views; every public call does it first, and a NavLink click reaches
    // the service through the router subscription.
    void sync_route();

  private:
    enum class View { Notebook, Trash, Search, Settings };

    void rebuild();
    void build_rows();
    void build_sidebar();
    void build_preview();
    void publish_info();
    [[nodiscard]] Row make_row(const Entry& entry, int index) const;
    [[nodiscard]] Info make_info() const;
    [[nodiscard]] std::vector<Notebook> notebooks_in_order() const;
    [[nodiscard]] std::vector<int> targets() const;
    [[nodiscard]] bool editing() const;
    [[nodiscard]] bool dirty() const;
    [[nodiscard]] Snapshot snapshot() const;
    void apply_snapshot(const Snapshot& snapshot);
    void load_draft(const Entry& entry);
    void touch_draft(Note draft);
    void autosave_before_leaving();
    void go(const std::string& path, bool replace = false);
    void apply_path(const std::string& path);
    void leave_editor();
    void changed();
    void prefs_changed();
    void set_status(std::string code, int n = 0);
    static void on_route(void* self, const std::string& path);

    tessera::appfw::RouterService* router_;
    std::function<std::string()> now_;
    std::function<void()> on_change_;
    std::function<void()> on_prefs_;
    std::function<void(std::string)> on_export_;
    std::function<void()> on_import_;
    tessera::appfw::Observable<std::string>::Subscription route_subscription_;

    Library lib_;
    View view_ = View::Notebook;
    std::string route_;
    std::string observed_;
    std::string return_to_ = "/notebook/0";
    Filter filter_;
    std::string query_;
    std::string before_search_ = "/notebook/0";
    std::vector<int> ids_;
    int cursor_ = 0;
    std::set<int> checked_;
    std::vector<int> last_trashed_;
    std::vector<Notebook> folder_order_;

    Note draft_;
    Entry baseline_;
    History history_;
    int default_notebook_ = kInbox;
    std::string new_notebook_;
    std::string confirm_;
    std::string status_;
    int status_n_ = 0;
    std::string save_phase_ = "saved";
    bool menu_ = false;

    tessera::appfw::Observable<std::vector<Row>> rows_;
    tessera::appfw::Observable<std::vector<Folder>> folders_;
    tessera::appfw::Observable<std::vector<TagItem>> tags_;
    tessera::appfw::Observable<std::vector<Block>> blocks_;
    tessera::appfw::Observable<Note> current_;
    tessera::appfw::Observable<Info> info_;
    tessera::appfw::Observable<int> shown_;
    tessera::appfw::Observable<int> total_;
    tessera::appfw::Observable<int> checked_count_;
    tessera::appfw::Observable<int> trash_;
    tessera::appfw::Observable<int> words_;
    tessera::appfw::Observable<int> chars_;
    tessera::appfw::Observable<int> status_n_obs_;
    tessera::appfw::Observable<int> more_;
    int hidden_ = 0;
};

} // namespace notes
