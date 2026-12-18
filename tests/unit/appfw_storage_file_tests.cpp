// SPDX-License-Identifier: MIT
//
// Plain user-chosen files (issue #1247; docs/design/storage-module.md section 13): the envelope and
// the store's sandbox root are skipped, while the path rule, size bound, atomic replace,
// cancellation, permission errors and the I/O executor are the same as stored entries.

#include "appfw_storage_test_support.hpp"
#include "tessera/appfw/shell_path.hpp"
#include "tessera/hal/filesystem.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace storage_test {
namespace {

using tessera::appfw::StorageConfig;
using tessera::appfw::StorageErrorCode;

struct FileHarness {
    StorageConfig config;
    ManualIoExecutor executor;
    FakeFileSystem files;
    Storage store;

    static StorageConfig make_config() {
        StorageConfig config;
        config.root = "/store";
        config.max_file_bytes = 64;
        return config;
    }

    FileHarness()
        : config(make_config()),
          store(config, executor, files) {}

    void pump() {
        executor.run(8);
        executor.run_completions(8);
    }
};

void a_plain_file_round_trips_without_an_envelope() {
    FileHarness harness;
    const std::string path = "/home/user/chosen.json";
    const std::string payload = "{\"format\":\"tessera-notes\"}";

    std::expected<void, StorageError> written;
    bool write_done = false;
    expect(harness.store.write_file(path, payload, {},
                                    [&](std::expected<void, StorageError> status) {
                                        write_done = true;
                                        written = status;
                                    }),
           "the write is accepted");
    expect(!write_done, "the completion does not run inline");
    harness.pump();
    expect(write_done && written.has_value(), "the write completed");
    expect(harness.files.content_of(path) == payload,
           "the file holds exactly the payload, with no TSR1 header");
    expect(harness.files.content_of(path).rfind("TSR1", 0) != 0, "the envelope is skipped");
    expect(harness.files.temp_file_count() == 0, "no temp file survives the atomic replace");
    const std::vector<std::string> steps = harness.files.steps();
    const std::vector<std::string> expected{"create-directory", "write", "flush", "replace"};
    expect(steps == expected, "the plain write still uses the atomic replace sequence");

    std::expected<std::string, StorageError> loaded;
    bool read_done = false;
    expect(harness.store.read_file(path, {},
                                   [&](std::expected<std::string, StorageError> value) {
                                       read_done = true;
                                       loaded = std::move(value);
                                   }),
           "the read is accepted");
    expect(!read_done, "the read completion does not run inline");
    harness.pump();
    expect(read_done && loaded.has_value() && *loaded == payload,
           "the raw bytes read back unchanged");
}

void invalid_paths_are_refused_before_any_io() {
    FileHarness harness;
    CancellationSource live;
    const std::string too_long(tessera::appfw::kMaxShellPathBytes + 1, 'a');
    const std::string nul_path = std::string("/tmp/a\0b", 8);
    const std::string paths[] = {
        "", "relative/file.json", "/tmp/../etc/passwd", "/tmp/setup.exe", too_long, nul_path,
    };
    for (const std::string& path : paths) {
        int completions = 0;
        expect(!harness.store.read_file(path, live.token(), [&](auto) { ++completions; }),
               "an invalid read path is refused: " + path.substr(0, 16));
        expect(!harness.store.write_file(path, "data", live.token(), [&](auto) { ++completions; }),
               "an invalid write path is refused: " + path.substr(0, 16));
        expect(completions == 0, "a refused submit never invokes its completion");
    }
    expect(harness.files.calls.empty(), "no invalid path reached the file system");
    expect(harness.files.files.empty(), "nothing was written");

    // A `..` inside a file name is not traversal; absolute Windows and POSIX forms are accepted.
    for (const char* candidate : {"/tmp/a..b.txt", "C:\\Users\\notes.json"}) {
        const std::string path(candidate);
        expect(harness.store.write_file(path, "ok", {}, {}), "a valid path is accepted");
    }
}

void the_size_bound_is_enforced_on_both_directions() {
    StorageConfig config;
    config.root = "/store";
    config.max_file_bytes = 8;
    ManualIoExecutor executor;
    FakeFileSystem files;
    Storage store(config, executor, files);
    const std::string path = "/home/user/big.json";
    expect(!store.write_file(path, "123456789", {}, {}),
           "an oversized write is refused before posting");
    expect(files.calls.empty(), "an oversized write touches nothing");
    expect(store.write_file(path, "12345678", {}, {}), "the exact bound is accepted");
    executor.run(4);
    executor.run_completions(4);

    files.files["/home/user/big.json"] = "123456789";
    std::expected<std::string, StorageError> loaded;
    expect(
        store.read_file("/home/user/big.json", {}, [&](auto value) { loaded = std::move(value); }),
        "the read is posted");
    executor.run(4);
    executor.run_completions(4);
    expect(!loaded.has_value() && loaded.error().code == StorageErrorCode::TooLarge &&
               loaded.error().step == "read-file",
           "an oversized read reports TooLarge with its step");
}

void cancellation_before_and_during_a_write() {
    FileHarness harness;
    const std::string path = "/home/user/notes.json";
    harness.files.files[path] = "old";

    CancellationSource cancelled;
    cancelled.cancel();
    int completions = 0;
    expect(!harness.store.write_file(path, "new", cancelled.token(), [&](auto) { ++completions; }),
           "an already-cancelled write is not posted");
    expect(completions == 0, "no completion for a refused write");

    CancellationSource mid;
    harness.files.on_flush = [&mid] { mid.cancel(); };
    std::expected<void, StorageError> result;
    expect(harness.store.write_file(
               path, "new", mid.token(),
               [&](std::expected<void, StorageError> status) { result = status; }),
           "the write is posted");
    harness.pump();
    expect(!result.has_value() && result.error().code == StorageErrorCode::Cancelled,
           "a mid-write cancel reports Cancelled");
    expect(harness.files.content_of(path) == "old", "the target keeps its old bytes");
    expect(harness.files.temp_file_count() == 0, "the temp file is removed");
    const auto diagnostics = harness.store.diagnostics();
    expect(diagnostics.aborted_writes == 1 && diagnostics.temp_files_removed == 1,
           "the abort and cleanup are counted");

    CancellationSource read_cancel;
    read_cancel.cancel();
    expect(!harness.store.read_file(path, read_cancel.token(), [&](auto) { ++completions; }),
           "an already-cancelled read is not posted");
}

void permission_and_io_failures_map_and_redact_the_path() {
    FileHarness harness;
    const std::string path = "/home/user/private.json";
    harness.files.files[path] = "data";

    harness.files.fail = FailStep::Read;
    harness.files.deny_access = true;
    std::expected<std::string, StorageError> loaded;
    expect(harness.store.read_file(path, {}, [&](auto value) { loaded = std::move(value); }),
           "the read is posted");
    harness.pump();
    expect(!loaded.has_value() && loaded.error().code == StorageErrorCode::AccessDenied,
           "a refused read maps to AccessDenied");

    harness.files.fail = FailStep::Write;
    harness.files.deny_access = true;
    std::expected<void, StorageError> written;
    expect(harness.store.write_file(path, "new", {}, [&](auto status) { written = status; }),
           "the write is posted");
    harness.pump();
    expect(!written.has_value() && written.error().code == StorageErrorCode::AccessDenied &&
               written.error().step == "write-temp",
           "a refused write maps to AccessDenied at write-temp");
    expect(harness.files.content_of(path) == "data", "a refused write leaves the old content");

    const auto diagnostics = harness.store.diagnostics();
    expect(!diagnostics.entries.empty() && diagnostics.entries.back().entry == "user-file",
           "the diagnostic carries the redacted name, never the full path");
    for (const auto& entry : diagnostics.entries) {
        expect(entry.entry.find("/home/user") == std::string::npos,
               "no user path leaks into the diagnostics ring");
    }

    harness.files.fail = FailStep::None;
    harness.files.deny_access = false;
    std::expected<std::string, StorageError> missing;
    expect(harness.store.read_file("/home/user/absent.json", {},
                                   [&](auto value) { missing = std::move(value); }),
           "the missing read is posted");
    harness.pump();
    expect(!missing.has_value() && missing.error().code == StorageErrorCode::NotFound,
           "a missing plain file is NotFound");
}

void a_real_file_round_trips_through_the_native_backend() {
    namespace fs = std::filesystem;
    const fs::path root = fs::absolute(fs::path(TESSERA_STORAGE_SCRATCH_DIR) / "plain");
    std::error_code code;
    fs::remove_all(root, code);
    fs::create_directories(root, code);
    const fs::path target = root / "export.json";
    const std::string path = target.string();

    ManualIoExecutor executor;
    auto files = tessera::hal::create_native_file_system();
    StorageConfig config;
    config.root = (root / "store").string();
    Storage store(config, executor, *files);
    const std::string payload = "{\"format\":\"tessera-notes\",\"version\":2}";
    std::expected<void, StorageError> written;
    expect(store.write_file(path, payload, {}, [&](auto status) { written = status; }),
           "the native plain write is posted");
    executor.run(4);
    executor.run_completions(4);
    expect(written.has_value(), "the native plain write succeeded");
    expect(fs::path(path).extension() == ".json", "the user file keeps its extension");

    std::expected<std::string, StorageError> loaded;
    expect(store.read_file(path, {}, [&](auto value) { loaded = std::move(value); }),
           "the native plain read is posted");
    executor.run(4);
    executor.run_completions(4);
    expect(loaded.has_value() && *loaded == payload, "the native backend reads raw bytes back");
    expect(files->read(path, 1024).value_or("") == payload, "the file is truly plain JSON");
    fs::remove_all(root, code);
}

} // namespace

int run_file_tests() {
    a_plain_file_round_trips_without_an_envelope();
    invalid_paths_are_refused_before_any_io();
    the_size_bound_is_enforced_on_both_directions();
    cancellation_before_and_during_a_write();
    permission_and_io_failures_map_and_redact_the_path();
    a_real_file_round_trips_through_the_native_backend();
    return g_failures;
}

} // namespace storage_test
