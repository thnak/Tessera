// SPDX-License-Identifier: MIT
//
// Persistence through the appfw Storage service. Two entries, written atomically by Storage (temp
// file, flush, rename) off the UI thread: `notes` (the list) and `prefs` (the zustand store: search
// text, theme, language). zustand's `persist` middleware has no lowering (store-i18n-shims-v1.md
// section 3); `tessera::appfw::Persist` is the replacement the table points at, and it saves the
// generated store as it is, so the prefs need no serializer here.
//
// The notes list is the app's own record, one per line with \t between fields and \\ \t \n escapes,
// versioned by its first line. `parse_notes` and `format_notes` are pure functions the tests call
// directly.
#pragma once

#include "NotesUiStore.store.hpp"
#include "notes_service.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/persist.hpp"
#include "tessera/appfw/storage.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace notes {

[[nodiscard]] std::string format_notes(const std::vector<Note>& notes);
[[nodiscard]] std::expected<std::vector<Note>, std::string> parse_notes(std::string_view text);

class Persistence {
  public:
    // `storage` is borrowed and must outlive this object; so must `notes` and `ui`.
    Persistence(tessera::appfw::Storage& storage, NotesService& notes,
                tessera::store::NotesUiStore& ui);
    ~Persistence();
    Persistence(const Persistence&) = delete;
    Persistence& operator=(const Persistence&) = delete;

    // Posts both loads. A missing or corrupt entry keeps the defaults; `on_prefs` runs on the UI
    // thread when the prefs entry was read, so the caller can apply the theme and the language.
    void load(void (*on_prefs)(void* user, const gen::NotesUi& prefs), void* user);

    // The completions of the writes so far (a test or shutdown waits for these).
    [[nodiscard]] int saves_completed() const noexcept {
        return saves_completed_ + static_cast<int>(prefs_.saves_completed());
    }

  private:
    void save_notes();

    tessera::appfw::Storage* storage_;
    NotesService* notes_;
    tessera::store::NotesUiStore* ui_;
    tessera::appfw::Persist<tessera::store::NotesUiStore> prefs_;
    int saves_completed_ = 0;
};

} // namespace notes
