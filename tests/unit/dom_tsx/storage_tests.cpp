// SPDX-License-Identifier: MIT
//
// `useStorage` and `useStorageJson` from TSX (ADR-110, issue #1527), end to end under TestApp.
// `Profile.g.hpp` and `Mirror.g.hpp` are generated at build time from tests/fixtures/dom_tsx by the
// real code generator; the service is a real `StateStorage` over a real `Storage` on the app's
// `ManualIoExecutor` and `FakeFileSystem`, so a load and a save are the production path with
// deterministic timing.

#include "Mirror.hpp"
#include "Profile.hpp"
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

class StorageApp final : public testing::TestApp {
public:
    StorageApp()
        : storage_(appfw::StorageConfig{.root = "/data"}, executor(), files()),
          state_(storage_) {
        testing::expect(provide<appfw::StateStorage>(state_).has_value(), "the service provides");
        testing::expect(prepare().has_value(), "the registry prepares");
    }

    void build_scene() override {
        mount(profile_, *services());
        mount(mirror_, *services());
    }

    // Writes an entry the way a previous run would have, and lets the write finish.
    void seed(const std::string& key, const std::string& value) {
        const bool posted = storage_.save(appfw::StateStorage::entry_name(key), value, {},
                                          [](std::expected<void, appfw::StorageError>) {});
        testing::expect(posted, "the seed is posted");
        settle();
    }

    // The stored text of a key, read back through Storage.
    std::optional<std::string> stored(const std::string& key) {
        std::optional<std::string> out;
        const bool posted =
            storage_.load(appfw::StateStorage::entry_name(key), {},
                          [&](std::expected<appfw::StoredValue, appfw::StorageError> value) {
                              if (value) {
                                  out = value->data;
                              }
                          });
        testing::expect(posted, "the read is posted");
        settle();
        return out;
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
    domtsx::Profile profile_;
    domtsx::Mirror mirror_;
};

void test_defaults_until_nothing_is_stored() {
    testing::note_case("defaults_until_nothing_is_stored");
    StorageApp app;
    app.build();
    app.settle();
    testing::expect_eq(app.text(2001), std::string("anon"), "string default");
    testing::expect_eq(app.text(2002), std::string("0"), "int default");
    testing::expect_eq(app.text(2003), std::string("light"), "bool default");
    testing::expect_eq(app.text(2004), std::string("0.5"), "float default");
    testing::expect_eq(app.text(2005), std::string("none"), "json string default");
    testing::expect_eq(app.state().loads_posted(), std::size_t{5}, "one load per distinct key");
    testing::expect_eq(app.state().failures(), std::size_t{0}, "a first launch is not a failure");
}

void test_stored_values_replace_defaults() {
    testing::note_case("stored_values_replace_defaults");
    StorageApp app;
    app.seed("profile.name", "stored");
    app.seed("profile.visits", "7");
    app.seed("profile.dark", "true");
    app.seed("profile.ratio", "oops"); // not JSON: the default stays
    app.seed("profile.motto", "\"say \\\"hi\\\"\"");
    app.build();
    testing::expect_eq(app.text(2001), std::string("anon"),
                       "a load is async: the default shows first");
    app.settle();
    testing::expect_eq(app.text(2001), std::string("stored"), "raw string loaded");
    testing::expect_eq(app.text(2101), std::string("stored"),
                       "a second component on the key sees it");
    testing::expect_eq(app.text(2002), std::string("7"), "int loaded");
    testing::expect_eq(app.text(2003), std::string("dark"), "bool loaded");
    testing::expect_eq(app.text(2004), std::string("0.5"), "a malformed entry keeps the default");
    testing::expect_eq(app.text(2005), std::string("say \"hi\""), "json string loaded");
    testing::expect_eq(app.state().rejected(), std::size_t{1}, "the malformed entry is counted");
}

void test_a_write_is_saved_and_typed() {
    testing::note_case("a_write_is_saved_and_typed");
    StorageApp app;
    app.build();
    app.settle();
    testing::expect(app.tap(2007), "the button taps");
    app.settle();
    testing::expect_eq(app.text(2002), std::string("1"), "int written");
    testing::expect_eq(app.text(2003), std::string("dark"), "bool written");
    testing::expect_eq(app.text(2004), std::string("0.25"), "float written");
    testing::expect_eq(app.stored("profile.visits").value_or("<none>"), std::string("1"),
                       "int stored as JSON");
    testing::expect_eq(app.stored("profile.dark").value_or("<none>"), std::string("true"),
                       "bool stored as JSON");
    testing::expect_eq(app.stored("profile.ratio").value_or("<none>"), std::string("0.25"),
                       "float stored as JSON");
    testing::expect_eq(app.stored("profile.motto").value_or("<none>"),
                       std::string("\"say \\\"hi\\\"\""), "string stored quoted and escaped");
    testing::expect_eq(app.stored("profile.name").value_or("<none>"), std::string("<none>"),
                       "an untouched key writes nothing");
}

void test_components_on_one_key_stay_in_step() {
    testing::note_case("components_on_one_key_stay_in_step");
    StorageApp app;
    app.build();
    app.settle();
    testing::expect(app.tap(2102), "the mirror button taps");
    app.settle();
    testing::expect_eq(app.text(2101), std::string("mirror"), "the writer shows it");
    testing::expect_eq(app.text(2001), std::string("mirror"), "the other component follows");
    testing::expect_eq(app.stored("profile.name").value_or("<none>"), std::string("mirror"),
                       "raw string stored as is");
    const std::size_t saves = app.state().saves_posted();
    testing::expect(app.tap(2102), "tap again with the same value");
    app.settle();
    testing::expect_eq(app.state().saves_posted(), saves, "an unchanged write saves nothing");
}

void test_typing_persists() {
    testing::note_case("typing_persists");
    StorageApp app;
    app.build();
    app.settle();
    testing::expect(app.type_text(2006, "ada"), "the field takes text");
    app.settle();
    testing::expect_eq(app.text(2001), std::string("ada"), "typed text reaches the state");
    testing::expect_eq(app.text(2101), std::string("ada"), "and the other component");
    testing::expect_eq(app.stored("profile.name").value_or("<none>"), std::string("ada"),
                       "and the store");
    testing::expect_eq(app.state().failures(), std::size_t{0}, "no failure");
}

void test_a_write_before_the_load_wins() {
    testing::note_case("a_write_before_the_load_wins");
    StorageApp app;
    app.seed("profile.name", "old");
    app.build();
    // The tap runs before the load completion is drained.
    testing::expect(app.tap(2102), "tapped before settle");
    app.settle();
    testing::expect_eq(app.text(2001), std::string("mirror"), "the newer local write wins");
}

void test_a_corrupt_store_keeps_defaults() {
    testing::note_case("a_corrupt_store_keeps_defaults");
    StorageApp app;
    app.files().fail_at(appfw::FailStep::Read);
    app.build();
    app.settle();
    testing::expect_eq(app.text(2001), std::string("anon"), "default kept when the read fails");
    testing::expect(app.state().failures() > 0, "the failure is counted");
}

} // namespace

int main() {
    test_defaults_until_nothing_is_stored();
    test_stored_values_replace_defaults();
    test_a_write_is_saved_and_typed();
    test_components_on_one_key_stay_in_step();
    test_typing_persists();
    test_a_write_before_the_load_wins();
    test_a_corrupt_store_keeps_defaults();
    if (testing::failures() != 0) {
        return 1;
    }
    tessera::testing::out() << "dom tsx storage tests passed\n";
    return 0;
}
