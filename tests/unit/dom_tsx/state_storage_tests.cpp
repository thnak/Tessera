// SPDX-License-Identifier: MIT
//
// `StateStorage` and the `useStorage` text codecs (ADR-118, issue #1527), without a component: the
// cache, the coalesced save, the notifications and the failure paths, on a `ManualIoExecutor` over
// a `FakeFileSystem` so every step is deterministic.

#include "tessera/appfw/filesystem_fake.hpp"
#include "tessera/appfw/state_codec.hpp"
#include "tessera/appfw/state_storage.hpp"
#include "tessera/appfw/storage.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace appfw = tessera::appfw;
namespace testing = tessera::testing;

struct Rig {
    tessera::runtime::ManualIoExecutor executor{64};
    appfw::FakeFileSystem files;
    appfw::Storage storage{appfw::StorageConfig{.root = "/data"}, executor, files};
    appfw::StateStorage state{storage};

    void drain() {
        for (int i = 0;
             i < 64 && (executor.pending_work() > 0 || executor.pending_completions() > 0); ++i) {
            executor.run(16);
            executor.run_completions(16);
        }
    }
    std::string stored(const std::string& key) {
        std::string out = "<none>";
        (void)storage.load(appfw::StateStorage::entry_name(key), {},
                           [&](std::expected<appfw::StoredValue, appfw::StorageError> value) {
                               if (value) {
                                   out = value->data;
                               }
                           });
        drain();
        return out;
    }
};

struct Listener {
    std::vector<std::string> seen;
    static void on_change(void* context, std::string_view text) {
        static_cast<Listener*>(context)->seen.emplace_back(text);
    }
};

void test_codecs() {
    testing::note_case("codecs");
    std::string text;
    testing::expect(appfw::state_json_decode(
                        appfw::state_json_encode(std::string_view("a\"b\\c\n\t\x01")), text) &&
                        text == "a\"b\\c\n\t\x01",
                    "a string round-trips through its escapes");
    testing::expect(appfw::state_json_encode(std::string_view("x")) == "\"x\"", "quoted");
    testing::expect(appfw::state_json_decode("\"\\u00e9\\u20ac\"", text) &&
                        text == "\xC3\xA9\xE2\x82\xAC",
                    "unicode escapes decode to UTF-8");
    testing::expect(!appfw::state_json_decode("plain", text), "an unquoted string is not JSON");
    testing::expect(!appfw::state_json_decode("\"a\"b\"", text), "an inner quote is rejected");
    testing::expect(!appfw::state_json_decode("\"bad\\q\"", text), "an unknown escape is rejected");
    std::int32_t integer = 0;
    testing::expect(appfw::state_json_decode(" 42 ", integer) && integer == 42, "int");
    testing::expect(!appfw::state_json_decode("4x", integer) && integer == 42,
                    "malformed int keeps");
    testing::expect(!appfw::state_json_decode("1.5", integer), "a fraction is not an int");
    double number = 0.0;
    testing::expect(appfw::state_json_decode(appfw::state_json_encode(0.1), number) &&
                        number == 0.1,
                    "double round-trips exactly");
    bool flag = false;
    testing::expect(appfw::state_json_decode("true", flag) && flag, "true");
    testing::expect(!appfw::state_json_decode("yes", flag), "not a bool");
    testing::expect(appfw::state_json_encode(false) == "false", "false");
}

void test_keys_and_entry_names() {
    testing::note_case("keys_and_entry_names");
    testing::expect(appfw::StateStorage::entry_name("a.b-c_d") == "state.a%2Eb-c_d",
                    "a dot is escaped: " + appfw::StateStorage::entry_name("a.b-c_d"));
    testing::expect(appfw::StateStorage::entry_name("../x") == "state.%2E%2E%2Fx",
                    "traversal is escaped");
    testing::expect(appfw::StateStorage::is_valid_key("profile.name"), "a normal key is valid");
    testing::expect(!appfw::StateStorage::is_valid_key(""), "empty is not");
    testing::expect(!appfw::StateStorage::is_valid_key(std::string(97, 'k')), "too long is not");
    Rig rig;
    Listener listener;
    testing::expect(rig.state.subscribe("", &Listener::on_change, &listener) == 0,
                    "an invalid key gives no handle");
    testing::expect(rig.state.failures() == 1, "and counts a failure");
}

void test_load_write_and_notify() {
    testing::note_case("load_write_and_notify");
    Rig rig;
    (void)rig.storage.save(appfw::StateStorage::entry_name("k"), "stored", {},
                           [](std::expected<void, appfw::StorageError>) {});
    rig.drain();
    Listener first;
    Listener second;
    appfw::StorageSlot a;
    appfw::StorageSlot b;
    testing::expect(a.bind(rig.state, "k", &Listener::on_change, &first), "binds");
    testing::expect(b.bind(rig.state, "k", &Listener::on_change, &second), "binds again");
    testing::expect(!a.cached().has_value(), "nothing cached before the load completes");
    testing::expect(rig.state.loads_posted() == 1, "one load for one key");
    rig.drain();
    testing::expect(first.seen == std::vector<std::string>{"stored"} &&
                        second.seen == std::vector<std::string>{"stored"},
                    "every subscriber hears the loaded value");
    testing::expect(a.cached().value_or("") == "stored", "and it is cached");

    a.write("next");
    testing::expect(first.seen.size() == 1 && second.seen.back() == "next",
                    "the writer is not told, the other subscriber is");
    rig.drain();
    testing::expect(rig.stored("k") == "next", "the write reached storage");
    const std::size_t saves = rig.state.saves_posted();
    a.write("next");
    testing::expect(rig.state.saves_posted() == saves, "an unchanged write posts nothing");

    b.unbind();
    a.write("again");
    testing::expect(second.seen.back() == "next", "an unbound slot hears nothing");
    Listener late;
    appfw::StorageSlot c;
    (void)c.bind(rig.state, "k", &Listener::on_change, &late);
    testing::expect(c.cached().value_or("") == "again",
                    "a late subscriber reads the cache at once");
    testing::expect(rig.state.loads_posted() == 1, "and no second load is posted");
}

void test_saves_coalesce() {
    testing::note_case("saves_coalesce");
    Rig rig;
    Listener listener;
    appfw::StorageSlot slot;
    (void)slot.bind(rig.state, "k", &Listener::on_change, &listener);
    rig.drain();
    slot.write("1");
    slot.write("2");
    slot.write("3");
    slot.write("4");
    testing::expect(rig.state.saves_posted() == 1, "one save in flight, the rest pending");
    rig.drain();
    testing::expect(rig.state.saves_posted() == 2, "then one for the newest value");
    testing::expect(rig.stored("k") == "4", "the newest value is what is stored");
    testing::expect(rig.state.failures() == 0, "no failure");
}

void test_a_write_beats_a_late_load() {
    testing::note_case("a_write_beats_a_late_load");
    Rig rig;
    (void)rig.storage.save(appfw::StateStorage::entry_name("k"), "old", {},
                           [](std::expected<void, appfw::StorageError>) {});
    rig.drain();
    Listener listener;
    appfw::StorageSlot slot;
    (void)slot.bind(rig.state, "k", &Listener::on_change, &listener);
    slot.write("new"); // before the load result is drained
    rig.drain();
    testing::expect(slot.cached().value_or("") == "new", "the newer write wins");
    testing::expect(listener.seen.empty(), "and nothing is pushed back to the writer");
    testing::expect(rig.stored("k") == "new", "and it is what is stored");
}

void test_failures_are_counted() {
    testing::note_case("failures_are_counted");
    Rig rig;
    rig.files.fail_at(appfw::FailStep::Read);
    Listener listener;
    appfw::StorageSlot slot;
    (void)slot.bind(rig.state, "k", &Listener::on_change, &listener);
    rig.drain();
    testing::expect(!slot.cached().has_value() && listener.seen.empty(),
                    "a failed read keeps the default");
    testing::expect(rig.state.failures() >= 1, "and is counted");
    rig.files.fail_at(appfw::FailStep::None);
    rig.files.fail_at(appfw::FailStep::Replace);
    slot.write("v");
    rig.drain();
    testing::expect(rig.state.failures() >= 2, "a failed save is counted");
    testing::expect(slot.cached().value_or("") == "v", "the in-memory value still holds");
}

} // namespace

int main() {
    test_codecs();
    test_keys_and_entry_names();
    test_load_write_and_notify();
    test_saves_coalesce();
    test_a_write_beats_a_late_load();
    test_failures_are_counted();
    if (testing::failures() != 0) {
        return 1;
    }
    tessera::testing::out() << "state storage tests passed\n";
    return 0;
}
