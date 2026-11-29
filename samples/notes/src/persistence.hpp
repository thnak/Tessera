// SPDX-License-Identifier: MIT
//
// Persistence through the appfw Storage service. Three entries, written atomically by Storage (temp
// file, flush, rename) off the UI thread:
//   `notes`              the library as JSON (transfer.hpp: the same format an export writes)
//   `prefs`              the zustand store (theme, language, font scale), saved as it is by
//                        `tessera::appfw::Persist` (zustand's `persist` middleware has no lowering,
//                        store-i18n-shims-v1.md section 3)
//   `settings`           the service's settings (default notebook, sort, pinned filter)
//   `notes-export.json`  what Export writes and Import reads (a Storage entry carries an envelope,
//   so
//                        it is not a plain .json file a user could pick: docs/guides/native-app.md)
//
// The settings format is one `key<TAB>value` record per line with \\ \t \n escapes, versioned by
// its first line. `parse_settings` and `format_settings` are pure functions the tests call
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

namespace notes {

[[nodiscard]] std::string format_settings(const ServicePrefs& settings);
[[nodiscard]] std::expected<ServicePrefs, std::string> parse_settings(std::string_view text);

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
    void save_settings();
    void write(const char* name, std::string data);
    void export_notes(std::string json);
    void import_notes();

    tessera::appfw::Storage* storage_;
    NotesService* notes_;
    tessera::store::NotesUiStore* ui_;
    tessera::appfw::Persist<tessera::store::NotesUiStore> prefs_;
    ServicePrefs saved_settings_;
    int saves_completed_ = 0;
    int pending_ = 0;
    bool failed_ = false;
};

} // namespace notes
