// SPDX-License-Identifier: MIT
//
// The notes data service the UI reads and drives (ui/services.json, `tessera.sample.notes`). It is
// plain C++ over appfw observables, with no window, no file and no clock of its own: persistence
// (persistence.hpp) hooks `set_on_change`, and the timestamp comes from the `now` function the
// composition root passes, so a TestApp test is deterministic.
//
// The draft being edited lives here (`current`), not in the screen: the TSX editor binds its fields
// to it, so leaving and re-entering a route loses nothing and Ctrl+S, the Save button and a test
// all commit the same value.
#pragma once

#include "notes_types.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/router_service.hpp"
#include "tessera/appfw/service_id.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <functional>
#include <string>
#include <vector>

namespace notes {

using Note = gen::Note;

class NotesService {
  public:
    static constexpr tessera::appfw::ServiceId kServiceId =
        tessera::appfw::service_id("tessera.sample.notes");

    NotesService(tessera::ui::UpdateScheduler& scheduler, tessera::appfw::RouterService& router,
                 std::function<std::string()> now);

    // The manifest surface (ui/services.json): what TSX may call.
    void search(const std::string& query);
    void open(int id);
    void edit_title(const std::string& text);
    void edit_body(const std::string& text);
    void commit();
    void remove_current();
    void move(int delta);
    void open_selected();

    // The manifest observables: the visible rows, the draft, and the total.
    [[nodiscard]] tessera::appfw::Observable<std::vector<Note>>& items() noexcept { return items_; }
    [[nodiscard]] tessera::appfw::Observable<Note>& current() noexcept { return current_; }
    [[nodiscard]] tessera::appfw::Observable<int>& count() noexcept { return count_; }

    // The app side: the stored notes (newest first), replaced wholesale when a load completes, and
    // the hook persistence uses to learn about a change.
    [[nodiscard]] const std::vector<Note>& all() const noexcept { return all_; }
    void load(std::vector<Note> notes);
    void set_on_change(std::function<void()> on_change) { on_change_ = std::move(on_change); }

  private:
    void rebuild();
    [[nodiscard]] bool matches(const Note& note) const;
    // The chords are window-wide, so the service answers only on the route they belong to.
    [[nodiscard]] bool on_list() const;
    [[nodiscard]] bool on_editor() const;

    tessera::appfw::RouterService* router_;
    std::function<std::string()> now_;
    std::function<void()> on_change_;
    std::vector<Note> all_;
    std::vector<int> visible_ids_;
    std::string query_;
    int selected_ = 0;
    tessera::appfw::Observable<std::vector<Note>> items_;
    tessera::appfw::Observable<Note> current_;
    tessera::appfw::Observable<int> count_;
};

} // namespace notes
