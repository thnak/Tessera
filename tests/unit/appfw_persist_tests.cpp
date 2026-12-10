// SPDX-License-Identifier: MIT
//
// Persisting a store through Storage (issue #1227): the field format, the entry envelope, and the
// `Persist` adapter over a fake disk. The `Store` here is hand-written to the shape the code
// generator emits (emit_store.cpp), so the adapter is tested without a build-time generation step;
// codegen_store_tsx_runtime_tests covers the generated codec itself.
// Deterministic: ManualIoExecutor, an in-memory file system, a manual scheduler flush.

#include "tessera/testing/err_stream.hpp"
#include "appfw_storage_test_support.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/persist.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace {

using namespace storage_test;
using tessera::appfw::Observable;
using tessera::appfw::Persist;
using tessera::appfw::PersistReader;
using tessera::appfw::PersistStatus;
using tessera::appfw::PersistWriter;

struct Prefs {
    std::string query = "";
    bool dark = false;
    int volume = 5;
    double scale = 1.0;
    bool operator==(const Prefs&) const = default;
};

class PrefsStore {
public:
    using State = Prefs;
    static constexpr std::uint32_t kPersistVersion = 2;

    explicit PrefsStore(tessera::ui::UpdateScheduler& scheduler)
        : state_(scheduler, Prefs{}) {}
    Observable<State>& state() noexcept {
        return state_;
    }

    static std::string persist_encode(const State& value) {
        PersistWriter out;
        out.field("query", value.query);
        out.field("dark", value.dark);
        out.field("volume", value.volume);
        out.field("scale", value.scale);
        return out.take();
    }
    static State persist_decode(std::string_view body) {
        State value;
        const PersistReader in(body);
        (void)in.read("query", value.query);
        (void)in.read("dark", value.dark);
        (void)in.read("volume", value.volume);
        (void)in.read("scale", value.scale);
        return value;
    }

private:
    Observable<State> state_;
};

void fields_round_trip_and_stay_tolerant() {
    Prefs prefs{"tab\there\nline \\ back\r", true, -7, 0.1};
    const std::string body = PrefsStore::persist_encode(prefs);
    expect(PrefsStore::persist_decode(body) == prefs, "every scalar survives, escapes included");

    const Prefs partial =
        PrefsStore::persist_decode("dark\t1\nunknown\tx\nvolume\tnope\nnoseparator\n");
    expect(partial.dark && partial.volume == 5 && partial.query.empty(),
           "unknown fields are ignored, malformed and absent ones keep the default");
    expect(PrefsStore::persist_decode("volume\t1\nvolume\t2\n").volume == 2,
           "the last occurrence of a name wins");

    // `persist_unwrap` returns views into its argument, so the wrapped text has to outlive them.
    const std::string wrapped = tessera::appfw::persist_wrap(3, "a\tb\n");
    const auto entry = tessera::appfw::persist_unwrap(wrapped);
    expect(entry && entry->version == 3 && entry->body == "a\tb\n", "the envelope round-trips");
    expect(!tessera::appfw::persist_unwrap("nope\nx"), "a foreign payload is not an entry");
    expect(!tessera::appfw::persist_unwrap("tessera-persist vx\nx"),
           "a bad version is not an entry");
    expect(!tessera::appfw::persist_unwrap("tessera-persist v1"), "no body line is not an entry");
}

struct Rig {
    Rig()
        : storage(StorageConfig{"/store", 4096, Durability::BestEffort, 1, 8}, executor, files),
          store(scheduler) {}

    void run() {
        executor.run(64);
        executor.run_completions(64);
    }
    void flush() {
        (void)scheduler.flush();
    }

    ManualIoExecutor executor;
    FakeFileSystem files;
    Storage storage;
    tessera::ui::UpdateScheduler scheduler;
    PrefsStore store;
};

std::optional<PersistStatus> load_status(Rig& rig, Persist<PrefsStore>& persist) {
    std::optional<PersistStatus> status;
    expect(persist.load([&](PersistStatus s) { status = s; }), "the load was posted");
    rig.run();
    return status;
}

void a_change_is_saved_after_the_flush_and_restored_after_a_restart() {
    Rig first;
    Persist<PrefsStore> persist(first.storage, first.store, {.name = "prefs"});
    expect(load_status(first, persist) == PersistStatus::NotFound, "a first launch finds nothing");

    first.store.state().set(Prefs{"find", true, 9, 2.5});
    first.store.state().set(Prefs{"find me", true, 9, 2.5});
    expect(persist.saves_posted() == 0, "set() alone posts nothing");
    first.flush();
    first.run();
    expect(persist.saves_posted() == 1 && persist.saves_completed() == 1,
           "two sets in one tick are one save");

    // A second run over the same disk.
    Rig second;
    second.files.files = first.files.files;
    Persist<PrefsStore> again(second.storage, second.store, {.name = "prefs"});
    expect(load_status(second, again) == PersistStatus::Loaded, "the entry is read back");
    expect(second.store.state().get() == Prefs{"find me", true, 9, 2.5},
           "the saved state is applied");
    second.flush();
    second.run();
    expect(again.saves_posted() == 0, "applying a load is not echoed back as a save");
}

void saving_waits_for_the_load() {
    Rig rig;
    Persist<PrefsStore> persist(rig.storage, rig.store, {.name = "prefs"});
    rig.store.state().set(Prefs{"early", false, 5, 1.0});
    rig.flush();
    expect(persist.saves_posted() == 0 && !persist.loaded(), "no save before the load completed");
    (void)load_status(rig, persist);
    expect(persist.loaded(), "loaded after the completion");
    rig.store.state().set(Prefs{"later", false, 5, 1.0});
    rig.flush();
    expect(persist.saves_posted() == 1, "saving starts once the load completed");
}

void corruption_keeps_defaults_and_saving_works() {
    Rig rig;
    rig.files.files["/store/prefs"] = "not an envelope at all";
    Persist<PrefsStore> persist(rig.storage, rig.store, {.name = "prefs"});
    expect(load_status(rig, persist) == PersistStatus::Unreadable, "a corrupt entry is unreadable");
    expect(rig.store.state().get() == Prefs{}, "the defaults are kept");
    expect(rig.storage.diagnostics().corruptions == 1, "Storage recorded the corruption");
    rig.store.state().set(Prefs{"x", false, 5, 1.0});
    rig.flush();
    rig.run();
    expect(persist.saves_completed() == 1, "a later change replaces the corrupt entry");
}

void a_foreign_entry_and_a_bad_name_are_reported() {
    Rig rig;
    rig.storage.save("prefs", "just text", {}, {});
    rig.run();
    Persist<PrefsStore> persist(rig.storage, rig.store, {.name = "prefs"});
    expect(load_status(rig, persist) == PersistStatus::BadEntry, "a non-persist entry is BadEntry");

    Persist<PrefsStore> bad(rig.storage, rig.store, {.name = "../escape"});
    expect(!bad.load(), "an invalid name is not posted");
    expect(bad.loaded(), "and does not hold saving back");
}

void versions_migrate_or_block() {
    Rig rig;
    rig.storage.save("prefs", tessera::appfw::persist_wrap(1, "dark\t1\nvolume\t3\n"), {}, {});
    rig.run();
    Persist<PrefsStore> plain(rig.storage, rig.store, {.name = "prefs"});
    expect(load_status(rig, plain) == PersistStatus::Loaded, "an older entry decodes as is");
    expect(rig.store.state().get().dark && rig.store.state().get().volume == 3, "its fields apply");
    rig.run();
    expect(plain.saves_posted() == 1, "an upgraded entry is rewritten once at the new version");
    const auto rewritten = rig.storage.diagnostics().writes;
    expect(rewritten >= 2, "both writes completed");

    Rig migrating;
    migrating.storage.save("prefs", tessera::appfw::persist_wrap(1, "loud\t8\n"), {}, {});
    migrating.run();
    int from = 0;
    Persist<PrefsStore> hook(migrating.storage, migrating.store,
                             {.name = "prefs",
                              .migrate = [&](std::uint32_t version,
                                             std::string_view body) -> std::optional<std::string> {
                                  from = static_cast<int>(version);
                                  return body == "loud\t8\n"
                                             ? std::optional<std::string>("volume\t8\n")
                                             : std::nullopt;
                              }});
    expect(load_status(migrating, hook) == PersistStatus::Loaded && from == 1 &&
               migrating.store.state().get().volume == 8,
           "the hook renames a field and the result is decoded");

    Rig rejecting;
    rejecting.storage.save("prefs", tessera::appfw::persist_wrap(1, "x\t1\n"), {}, {});
    rejecting.run();
    Persist<PrefsStore> reject(
        rejecting.storage, rejecting.store,
        {.name = "prefs",
         .migrate = [](std::uint32_t, std::string_view) -> std::optional<std::string> {
             return std::nullopt;
         }});
    expect(load_status(rejecting, reject) == PersistStatus::MigrationFailed,
           "a rejecting hook is MigrationFailed");
    expect(rejecting.store.state().get() == Prefs{}, "and keeps the defaults");

    Rig future;
    future.storage.save("prefs", tessera::appfw::persist_wrap(9, "volume\t1\n"), {}, {});
    future.run();
    Persist<PrefsStore> newer(future.storage, future.store, {.name = "prefs"});
    expect(load_status(future, newer) == PersistStatus::FutureVersion, "a newer entry is named");
    expect(!newer.saving_enabled(), "saving is disabled for the run");
    future.store.state().set(Prefs{"y", false, 5, 1.0});
    future.flush();
    future.run();
    expect(newer.saves_posted() == 0 &&
               future.files.content_of("/store/prefs").find("volume") != std::string::npos,
           "the newer build's entry is left alone");
}

void destroying_with_a_load_in_flight_is_safe() {
    Rig rig;
    bool called = false;
    {
        Persist<PrefsStore> persist(rig.storage, rig.store, {.name = "prefs"});
        (void)persist.load([&](PersistStatus) { called = true; });
    }
    rig.run();
    expect(!called, "a late completion is dropped");
}

} // namespace

int main() {
    fields_round_trip_and_stay_tolerant();
    a_change_is_saved_after_the_flush_and_restored_after_a_restart();
    saving_waits_for_the_load();
    corruption_keeps_defaults_and_saving_works();
    a_foreign_entry_and_a_bad_name_are_reported();
    versions_migrate_or_block();
    destroying_with_a_load_in_flight_is_safe();
    if (g_failures != 0) {
        tessera::testing::err() << "appfw_persist: " << g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "appfw_persist: ok\n";
    return 0;
}
