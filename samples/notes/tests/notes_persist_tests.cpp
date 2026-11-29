// SPDX-License-Identifier: MIT
//
// Persistence of the Notes app through the appfw Storage service over the TestApp's fake file
// system: the library and the prefs survive a restart, the save state follows the writes (including
// a failing one), and Export and Import go through Storage too. Run from the project root.

#include "test_support.hpp"

#include "persistence.hpp"
#include "seed.hpp"
#include "transfer.hpp"

#include "tessera/appfw/filesystem_fake.hpp"
#include "tessera/appfw/storage.hpp"

namespace {

using namespace notes_test;

tessera::appfw::StorageConfig storage_config() {
    tessera::appfw::StorageConfig config;
    config.root = "data";
    return config;
}

void test_library_and_prefs_survive_a_restart() {
    NotesApp app;
    app.build();
    (void)app.files().create_directory("data");
    tessera::appfw::Storage storage(storage_config(), app.executor(), app.files());
    notes::Persistence persistence(storage, app.service(), app.app_root().ui());
    persistence.load(nullptr, nullptr);
    app.settle(); // the first launch finds nothing

    notes::NotesService& service = app.service();
    service.new_note();
    app.settle_frame();
    service.edit_title("Persisted");
    service.edit_body("across launches");
    service.edit_tags("keep");
    app.settle_frame();
    testing::expect(has_text(app.root(), "Unsaved changes"),
                    "an edited draft is unsaved: " + joined(app.root()));
    service.commit();
    testing::expect(has_text(app.root(), "Saving...") || service.info().get().save == "saving",
                    "a write in flight shows Saving: " + service.info().get().save);
    app.settle();
    app.settle_frame();
    testing::expect(service.info().get().save == "saved" && has_text(app.root(), "Saved"),
                    "the save state returns to Saved when the write completes: " +
                        joined(app.root()));
    app.app_root().ui().setDark(true);
    app.app_root().ui().setLang("vi");
    app.app_root().ui().setScale("l");
    service.sort_by("title");
    service.toggle_pinned_filter();
    service.set_default_notebook(0);
    app.settle();
    testing::expect(persistence.saves_completed() >= 4, "the library and the prefs were written");

    // A second launch over the same files: its own scheduler, services and store.
    tessera::ui::UpdateScheduler scheduler2;
    notes::AppRootConfig config2;
    config2.now = [] { return std::string(); };
    auto second = notes::AppRoot::create(scheduler2, config2);
    testing::expect(second.has_value(), "the second composition root builds");
    if (!second) {
        return;
    }
    tessera::appfw::Storage storage2(storage_config(), app.executor(), app.files());
    notes::Persistence persistence2(storage2, (*second)->notes(), (*second)->ui());
    persistence2.load(nullptr, nullptr);
    app.settle();
    (void)scheduler2.flush();
    const auto& entries = (*second)->notes().library().entries;
    testing::expect(entries.size() == 1 && entries[0].title == "Persisted" &&
                        entries[0].body == "across launches" && entries[0].tags == "keep",
                    "the note is back after a restart");
    const auto& ui = (*second)->ui().state().get();
    testing::expect(ui.dark && ui.lang == "vi" && ui.scale == "l",
                    "the store's state is back after a restart");
    const notes::ServicePrefs prefs = (*second)->notes().prefs();
    testing::expect(prefs.sort == "title" && prefs.pinned_only && prefs.default_notebook == 1,
                    "the service's settings are back after a restart: " + prefs.sort);
}

void test_a_failing_write_is_reported() {
    NotesApp app;
    app.build();
    (void)app.files().create_directory("data");
    tessera::appfw::Storage storage(storage_config(), app.executor(), app.files());
    notes::Persistence persistence(storage, app.service(), app.app_root().ui());
    persistence.load(nullptr, nullptr);
    app.settle();
    app.files().fail_at(tessera::appfw::FailStep::Replace);
    app.service().open(0);
    app.service().edit_title("Doomed");
    app.service().commit();
    app.settle();
    app.settle_frame();
    testing::expect(app.service().info().get().save == "error" &&
                        has_text(app.root(), "Save failed"),
                    "a failed write says so: " + app.service().info().get().save);
    app.files().fail_at(tessera::appfw::FailStep::None);
    app.service().edit_body("again");
    app.service().commit();
    app.settle();
    testing::expect(app.service().info().get().save == "saved",
                    "the next successful write clears it");
}

void test_export_and_import_through_storage() {
    NotesApp app;
    app.build();
    (void)app.files().create_directory("data");
    tessera::appfw::Storage storage(storage_config(), app.executor(), app.files());
    notes::Persistence persistence(storage, app.service(), app.app_root().ui());
    persistence.load(nullptr, nullptr);
    app.settle();
    app.service().load(notes::seed_library(14));
    app.go("/settings");

    app.service().import_notes(); // nothing exported yet
    app.settle();
    app.settle_frame();
    testing::expect(has_text(app.root(), "Nothing to import: export first"),
                    "importing before exporting says so: " + joined(app.root()));

    testing::expect(app.tap_text("Export notes"), "Export is tappable");
    app.settle();
    app.settle_frame();
    testing::expect(has_text(app.root(), "Exported 14 notes"),
                    "the export reports its count: " + joined(app.root()));
    testing::expect(app.files().has_file("data/notes-export.json"),
                    "the export is a Storage entry");

    testing::expect(app.tap_text("Import notes"), "Import is tappable");
    app.settle();
    app.settle_frame();
    testing::expect(
        has_text(app.root(), "Imported 14 notes") && app.service().library().entries.size() == 28 &&
            app.service().library().notebooks.size() == 6,
        "importing adds the notes again under new ids, notebooks stay: " + joined(app.root()));

    // A damaged export is refused, nothing changes.
    app.files().put("data/notes-export.json", "garbage");
    const std::size_t before = app.service().library().entries.size();
    app.service().import_notes();
    app.settle();
    app.settle_frame();
    testing::expect(app.service().library().entries.size() == before &&
                        has_text(app.root(), "Nothing to import: export first"),
                    "a damaged export imports nothing");
}

void test_seeded_runs_stay_off_disk() {
    NotesApp app;
    app.build();
    (void)app.files().create_directory("data");
    tessera::appfw::Storage storage(storage_config(), app.executor(), app.files());
    notes::Persistence persistence(storage, app.service(), app.app_root().ui());
    app.service().load(notes::seed_library(14));
    app.service().set_on_change({}); // what main.cpp does for --seed
    app.service().bulk_pin();
    app.settle();
    testing::expect(!app.files().has_file("data/notes"),
                    "demo data is not written to the user's storage");
    testing::expect(app.service().info().get().save == "saved", "and the save state stays Saved");
}

} // namespace

int main() {
    test_library_and_prefs_survive_a_restart();
    test_a_failing_write_is_reported();
    test_export_and_import_through_storage();
    test_seeded_runs_stay_off_disk();
    return testing::failures();
}
