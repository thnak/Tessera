// SPDX-License-Identifier: MIT
//
// Records, lists and nullable values under `useStorageJson` (ADR-154), end to end under TestApp.
// The components are generated at build time from tests/fixtures/dom_tsx. The file system outlives
// each app, so a second `PersistApp` over it is a restart.

#include "Prefs.hpp"
#include "PrefsOld.hpp"
#include "tessera/appfw/filesystem_fake.hpp"
#include "tessera/appfw/state_record_codec.hpp"
#include "tessera/appfw/state_storage.hpp"
#include "tessera/appfw/storage.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"

#include <optional>
#include <string>

namespace {

namespace appfw = tessera::appfw;
namespace testing = tessera::testing;

template<typename Component> class PersistApp final : public testing::TestApp {
public:
    explicit PersistApp(appfw::FakeFileSystem& files)
        : storage_(appfw::StorageConfig{.root = "/data"}, executor(), files),
          state_(storage_) {
        testing::expect(provide<appfw::StateStorage>(state_).has_value(), "the service provides");
        testing::expect(prepare().has_value(), "the registry prepares");
    }

    void build_scene() override {
        mount(component_, *services());
    }

    void start() {
        build();
        settle();
    }

    // Writes a raw entry the way a previous run would have.
    void seed(const std::string& name, const std::string& value) {
        const bool posted =
            storage_.save(name, value, {}, [](std::expected<void, appfw::StorageError>) {});
        testing::expect(posted, "the seed is posted");
        settle();
    }

    std::optional<std::string> entry(const std::string& name) {
        std::optional<std::string> out;
        const bool posted = storage_.load(
            name, {}, [&](std::expected<appfw::StoredValue, appfw::StorageError> value) {
                if (value) {
                    out = value->data;
                }
            });
        testing::expect(posted, "the read is posted");
        settle();
        return out;
    }
    std::string stored(const std::string& key) {
        return entry(appfw::StateStorage::entry_name(key)).value_or("<none>");
    }
    std::string backup(const std::string& key) {
        return entry(appfw::StateStorage::backup_entry_name(key)).value_or("<none>");
    }

    [[nodiscard]] appfw::StateStorage& state() noexcept {
        return state_;
    }
    [[nodiscard]] std::string text(std::uint64_t id) const {
        return text_of(id).value_or("<absent>");
    }

private:
    appfw::Storage storage_;
    appfw::StateStorage state_;
    Component component_;
};

using NewApp = PersistApp<prefs::Prefs>;
using OldApp = PersistApp<prefsold::PrefsOld>;

const std::string kEntry = appfw::StateStorage::entry_name("p.prefs");

// Every byte of the stored form, so a change of format is a visible change of this test.
const std::string kWritten =
    R"({"theme":"dark","window":{"width":800,"height":600,"scale":1.5},"tags":[],)"
    R"("nickname":"Ada \"A\"","note":null})";

void test_records_and_lists_survive_a_restart() {
    testing::note_case("records_and_lists_survive_a_restart");
    appfw::FakeFileSystem files;
    {
        NewApp app(files);
        app.start();
        testing::expect_eq(app.text(2201), std::string("light"), "record default");
        testing::expect(app.tap(2210) && app.tap(2211), "the buttons tap");
        app.settle();
        testing::expect_eq(app.text(2204), std::string("named"), "the nullable member shows");
        testing::expect(app.tap(2211) && app.tap(2212), "the buttons tap again");
        app.settle();
        testing::expect_eq(app.stored("p.prefs"), kWritten, "the record text");
        testing::expect_eq(app.stored("p.todos"),
                           std::string(R"([{"id":1,"title":"tea","done":false,"due":null},)"
                                       R"({"id":2,"title":"tea","done":false,"due":null}])"),
                           "the list text");
        testing::expect_eq(app.stored("p.last"),
                           std::string(R"({"width":3,"height":4,"scale":0.25})"),
                           "the nullable record text");
    }
    NewApp app(files);
    app.start();
    testing::expect_eq(app.text(2201), std::string("dark"), "record field back");
    testing::expect_eq(app.text(2204), std::string("named"), "nullable field back");
    testing::expect_eq(app.text(2205), std::string("2"), "list back");
    testing::expect_eq(app.text(2206), std::string("kept"), "nullable record back");
    testing::expect_eq(app.state().failures(), std::size_t{0}, "no failure");
    testing::expect_eq(app.state().saves_posted(), std::size_t{0}, "a load writes nothing");
}

void test_an_added_field_keeps_the_default_and_the_rest() {
    testing::note_case("an_added_field_keeps_the_default_and_the_rest");
    appfw::FakeFileSystem files;
    {
        OldApp app(files);
        app.start();
        testing::expect(app.tap(2303), "the old app writes");
        app.settle();
    }
    NewApp app(files);
    app.start();
    testing::expect_eq(app.text(2201), std::string("old"), "the user's value");
    testing::expect_eq(app.text(2202), std::string("1"), "the stored nested value");
    testing::expect_eq(app.text(2204), std::string("unnamed"), "the new field's default");
    testing::expect(app.tap(2210), "the new app writes");
    app.settle();
    testing::expect(app.stored("p.prefs").find(R"("height":600)") != std::string::npos,
                    "an added nested member is written with its default");
    testing::expect_eq(app.backup("p.prefs"), std::string("<none>"), "nothing was at risk");
    testing::expect_eq(app.state().failures(), std::size_t{0}, "an addition is not a failure");
}

void test_a_removed_field_is_backed_up() {
    testing::note_case("a_removed_field_is_backed_up");
    appfw::FakeFileSystem files;
    {
        NewApp app(files);
        app.start();
        testing::expect(app.tap(2210), "the new app writes");
        app.settle();
    }
    OldApp app(files);
    app.start();
    testing::expect_eq(app.text(2301), std::string("dark"), "the known fields load");
    testing::expect_eq(app.text(2302), std::string("800"), "nested too");
    testing::expect_eq(app.backup("p.prefs"), kWritten, "the whole text is kept");
    testing::expect(app.tap(2303), "the old app writes");
    app.settle();
    testing::expect_eq(app.stored("p.prefs"),
                       std::string(R"({"theme":"old","window":{"width":800}})"),
                       "the dropped members are gone from the live entry");
    testing::expect_eq(app.backup("p.prefs"), kWritten, "and still in the backup");
    testing::expect_eq(app.state().failures(), std::size_t{0}, "a downgrade is not a failure");
}

void test_a_mismatch_keeps_the_default_and_the_data() {
    testing::note_case("a_mismatch_keeps_the_default_and_the_data");
    for (const char* bad : {R"({"theme":7})", R"({"theme":"x","window":[]})", R"([1])", "nonsense",
                            R"({"theme":"x","theme":"y"})", R"({"tags":["a",null]})"}) {
        appfw::FakeFileSystem files;
        NewApp app(files);
        app.seed(kEntry, bad);
        app.start();
        testing::expect_eq(app.text(2201), std::string("light"), bad);
        testing::expect_eq(app.text(2202), std::string("800"), "nothing of it is applied");
        testing::expect_eq(app.state().rejected(), std::size_t{1}, "counted once");
        testing::expect_eq(app.state().failures(), std::size_t{1}, "as a failure");
        testing::expect_eq(app.stored("p.prefs"), std::string(bad), "the entry is not touched");
        testing::expect_eq(app.backup("p.prefs"), std::string(bad), "and is copied");
        testing::expect(app.tap(2210), "the user changes it");
        app.settle();
        testing::expect_eq(app.backup("p.prefs"), std::string(bad), "the copy survives the write");
    }
}

void test_a_hostile_deep_entry_is_rejected() {
    testing::note_case("a_hostile_deep_entry_is_rejected");
    appfw::FakeFileSystem files;
    NewApp app(files);
    app.seed(appfw::StateStorage::entry_name("p.todos"),
             std::string(100000, '[') + std::string(100000, ']'));
    app.start();
    testing::expect_eq(app.text(2205), std::string("0"), "the default stays");
    testing::expect_eq(app.state().rejected(), std::size_t{1}, "counted");
}

void test_a_stored_list_member_shows() {
    testing::note_case("a_stored_list_member_shows");
    appfw::FakeFileSystem files;
    NewApp app(files);
    app.seed(kEntry, R"({"tags":["a","b"],"nickname":"n"})");
    app.start();
    testing::expect_eq(app.text(2203), std::string("2"), "the list member");
    testing::expect_eq(app.text(2204), std::string("named"), "the nullable member");
    testing::expect_eq(app.text(2202), std::string("800"), "an absent member keeps the default");
}

void test_a_null_member_is_lossy() {
    testing::note_case("a_null_member_is_lossy");
    appfw::FakeFileSystem files;
    NewApp app(files);
    app.seed(kEntry, R"({"theme":"mine","window":null})");
    app.start();
    testing::expect_eq(app.text(2201), std::string("mine"), "the rest of a lossy value loads");
    testing::expect_eq(app.text(2202), std::string("800"), "null where the type has none");
    testing::expect_eq(app.backup("p.prefs"), std::string(R"({"theme":"mine","window":null})"),
                       "and is backed up");
}

} // namespace

int main() {
    test_records_and_lists_survive_a_restart();
    test_an_added_field_keeps_the_default_and_the_rest();
    test_a_removed_field_is_backed_up();
    test_a_mismatch_keeps_the_default_and_the_data();
    test_a_hostile_deep_entry_is_rejected();
    test_a_stored_list_member_shows();
    test_a_null_member_is_lossy();
    if (testing::failures() != 0) {
        return 1;
    }
    tessera::testing::out() << "dom tsx persist tests passed\n";
    return 0;
}
