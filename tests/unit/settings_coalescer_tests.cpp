// SPDX-License-Identifier: MIT
//
// Latest-wins coalescing for settings writes (issue #1859, ADR-147 decision 5). Deterministic: a
// `ManualIoExecutor` runs the storage bodies and completions by hand, and the fake file system
// records every write step, so the assertions are about the exact number of writes - no thread, no
// sleep, no wall clock.

#include "tessera/appfw/filesystem_fake.hpp"
#include "tessera/appfw/settings_coalescer.hpp"
#include "tessera/appfw/storage.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <expected>
#include <string>
#include <utility>

namespace {

using tessera::appfw::FakeFileSystem;
using tessera::appfw::Settings;
using tessera::appfw::SettingsSaveCoalescer;
using tessera::appfw::Storage;
using tessera::appfw::StorageConfig;
using tessera::appfw::StorageError;
using tessera::appfw::StorageErrorCode;
using tessera::runtime::CancellationSource;
using tessera::runtime::IoLane;
using tessera::runtime::IoTask;
using tessera::runtime::ManualIoExecutor;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "settings_coalescer: " << message << "\n";
    }
    return condition;
}

Settings one(const std::string& value) {
    return Settings{{"k", value}};
}

std::size_t write_steps(const FakeFileSystem& files) {
    const std::vector<std::string> steps = files.steps();
    return static_cast<std::size_t>(std::count(steps.begin(), steps.end(), std::string("write")));
}

// Three saves while the first write is in flight collapse to two storage writes; the newest value
// wins, every completion runs once, and no intermediate value is written.
bool latest_wins_coalesces() {
    ManualIoExecutor executor(8, 8);
    FakeFileSystem files;
    StorageConfig config;
    config.root = "/store";
    Storage store(config, executor, files);
    SettingsSaveCoalescer coalescer(store);

    int completions = 0;
    bool all_ok = true;
    auto completion = [&](std::expected<void, StorageError> result) {
        ++completions;
        all_ok = all_ok && result.has_value();
    };

    bool ok =
        expect(coalescer.save("settings", one("a"), {}, completion), "the first save is submitted");
    ok = expect(coalescer.save("settings", one("b"), {}, completion),
                "a save during the write is queued") &&
         ok;
    ok = expect(coalescer.save("settings", one("c"), {}, completion),
                "a newer save replaces the queued value") &&
         ok;
    ok = expect(coalescer.stats().submitted == 1 && coalescer.stats().coalesced == 2,
                "only one write was submitted for three saves") &&
         ok;

    // First body and its completion: "a" is written, then "c" is submitted.
    ok = expect(executor.run_one(), "the first storage body ran") && ok;
    ok = expect(executor.pending_completions() == 1, "the first completion is enqueued") && ok;
    ok = expect(executor.run_completion_one(), "the first completion ran") && ok;
    ok = expect(coalescer.stats().submitted == 2 && coalescer.stats().completed == 1,
                "the coalesced value is submitted after the in-flight write") &&
         ok;

    // Second body and completion: the latest value lands and the queued callers are told.
    ok = expect(executor.run_one(), "the second storage body ran") && ok;
    ok = expect(executor.run_completion_one(), "the second completion ran") && ok;
    ok = expect(completions == 3, "every save's completion ran exactly once") &&
         expect(all_ok, "every save reported success") && ok;
    ok = expect(coalescer.stats().completed == 2 && coalescer.stats().failed == 0,
                "two writes completed, none failed") &&
         ok;
    ok = expect(write_steps(files) == 2, "the intermediate value was never written") && ok;

    std::expected<Settings, StorageError> loaded;
    bool loaded_once = false;
    ok = expect(store.load_settings("settings", {},
                                    [&](std::expected<Settings, StorageError> result) {
                                        loaded = std::move(result);
                                        loaded_once = true;
                                    }),
                "the saved settings can be read") &&
         ok;
    ok = expect(executor.run_one(), "the load body ran") && ok;
    ok = expect(executor.run_completion_one(), "the load completion ran") && ok;
    ok = expect(loaded_once && loaded.has_value() && loaded->size() == 1 &&
                    (*loaded)[0].second == "c",
                "the stored value is the latest one") &&
         ok;
    return ok;
}

// A submit the executor refuses completes the caller with Busy instead of dropping the completion.
bool refused_submit_reports_busy() {
    ManualIoExecutor executor(1, 1);
    FakeFileSystem files;
    StorageConfig config;
    config.root = "/store";
    Storage store(config, executor, files);
    SettingsSaveCoalescer coalescer(store);

    // Fill the only interactive slot with unrelated work.
    bool ok = expect(executor.post(IoTask{[] {}, {}, IoLane::Interactive}),
                     "the interactive lane is filled");
    bool ran = false;
    StorageErrorCode code = StorageErrorCode::None;
    const bool accepted =
        coalescer.save("settings", one("v"), {}, [&](std::expected<void, StorageError> result) {
            ran = true;
            if (!result) {
                code = result.error().code;
            }
        });
    ok = expect(!accepted, "the refused submission is reported to the caller") &&
         expect(ran, "the completion still ran") &&
         expect(code == StorageErrorCode::Busy, "the completion reports Busy") &&
         expect(coalescer.stats().rejected == 1 && coalescer.stats().submitted == 0,
                "the refusal is counted rather than the write") &&
         ok;
    (void)executor.clear();
    return ok;
}

// An already-cancelled token is refused as Cancelled, still completing the caller.
bool cancelled_submit_reports_cancelled() {
    ManualIoExecutor executor(4, 4);
    FakeFileSystem files;
    StorageConfig config;
    config.root = "/store";
    Storage store(config, executor, files);
    SettingsSaveCoalescer coalescer(store);

    CancellationSource source;
    source.cancel();
    bool ran = false;
    StorageErrorCode code = StorageErrorCode::None;
    const bool accepted = coalescer.save("settings", one("v"), source.token(),
                                         [&](std::expected<void, StorageError> result) {
                                             ran = true;
                                             if (!result) {
                                                 code = result.error().code;
                                             }
                                         });
    return expect(!accepted, "a cancelled save is not queued") &&
           expect(ran, "the cancelled completion ran") &&
           expect(code == StorageErrorCode::Cancelled, "the completion reports Cancelled");
}

} // namespace

int main() {
    bool ok = true;
    ok = latest_wins_coalesces() && ok;
    ok = refused_submit_reports_busy() && ok;
    ok = cancelled_submit_reports_cancelled() && ok;
    if (!ok) {
        tessera::testing::err() << "settings_coalescer: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "settings_coalescer: ok\n";
    return 0;
}
