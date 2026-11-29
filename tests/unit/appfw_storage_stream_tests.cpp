// SPDX-License-Identifier: MIT
//
// Issue #1047: streaming reads and writes (docs/design/storage-module.md section 11).
//
// A streamed write must be indistinguishable on disk from a whole-buffer `save` (same envelope,
// same atomicity) while never holding the payload in memory. Each failure row is induced through
// the library `FakeFileSystem`, so the assertions are about call order and the bytes left behind.
// One case drives the real file system under the build tree, because the fake cannot say whether
// the OS honours `append` / `write_at` / `read_at`.

#include "appfw_storage_test_support.hpp"
#include "tessera/appfw/filesystem_fake.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace storage_test {
namespace {

using tessera::appfw::ChunkSource;
using tessera::appfw::FailStep;
using tessera::appfw::StreamChunk;

using Fake = tessera::appfw::FakeFileSystem;
using Status = std::expected<void, StorageError>;

struct StreamHarness {
    explicit StreamHarness(std::size_t chunk_bytes = 4, std::uint64_t max_stream = 1 << 20)
        : config(make_config(chunk_bytes, max_stream)) {}

    static StorageConfig make_config(std::size_t chunk_bytes, std::uint64_t max_stream) {
        StorageConfig config;
        config.root = "/store";
        config.stream_chunk_bytes = chunk_bytes;
        config.max_stream_bytes = max_stream;
        return config;
    }

    StorageConfig config;
    ManualIoExecutor executor;
    Fake files;
    Storage store{config, executor, files};

    void pump() {
        executor.run(64);
        executor.run_completions(64);
    }

    // Saves `pieces` as chunks (the last one flagged) and returns the completion result.
    Status stream(std::string_view name, std::vector<std::string> pieces,
                  CancellationToken token = {}) {
        Status result = std::unexpected(StorageError{StorageErrorCode::Busy, "unset"});
        auto cursor = std::make_shared<std::size_t>(0);
        auto data = std::make_shared<std::vector<std::string>>(std::move(pieces));
        const bool started = store.save_stream(
            std::string(name),
            [cursor, data]() -> std::expected<StreamChunk, StorageError> {
                const std::size_t index = (*cursor)++;
                return StreamChunk{(*data)[index], index + 1 == data->size()};
            },
            token, [&](Status status) { result = status; });
        expect(started, "save_stream was accepted");
        pump();
        return result;
    }

    Status stream_with(ChunkSource source, CancellationToken token = {}) {
        Status result = std::unexpected(StorageError{StorageErrorCode::Busy, "unset"});
        expect(store.save_stream("doc", std::move(source), token,
                                 [&](Status status) { result = status; }),
               "save_stream was accepted");
        pump();
        return result;
    }

    Status read(std::string_view name, std::string& out) {
        Status result = std::unexpected(StorageError{StorageErrorCode::Busy, "unset"});
        expect(store.load_stream(
                   std::string(name),
                   [&](std::string_view chunk) {
                       out.append(chunk);
                       return true;
                   },
                   {}, [&](Status status) { result = status; }),
               "load_stream was accepted");
        pump();
        return result;
    }
};

void a_streamed_write_is_byte_identical_to_a_whole_buffer_save() {
    StreamHarness harness;
    expect(harness.stream("doc", {"hello ", "streamed ", "world"}).has_value(), "stream succeeds");

    harness.store.save("whole", "hello streamed world", {}, [](Status) {});
    harness.pump();
    expect(harness.files.content_of("/store/doc") == harness.files.content_of("/store/whole"),
           "same envelope bytes as save()");
    expect(harness.files.temp_file_count() == 0, "no temp file left");

    const std::vector<std::string> expected{"create-directory", "write",    "append", "append",
                                            "append",           "write-at", "flush",  "replace"};
    const std::vector<std::string> steps = harness.files.steps();
    expect(std::vector<std::string>(steps.begin(), steps.begin() + 8) == expected,
           "step order: placeholder, appends, header patch, flush, replace");

    bool loaded = false;
    harness.store.load("doc", {}, [&](std::expected<tessera::appfw::StoredValue, StorageError> v) {
        loaded = v && v->data == "hello streamed world";
    });
    harness.pump();
    expect(loaded, "load reads a streamed document");
}

void an_empty_stream_is_a_valid_empty_document() {
    StreamHarness harness;
    expect(harness.stream("empty", {""}).has_value(), "empty stream succeeds");
    std::string out = "x";
    out.clear();
    expect(harness.read("empty", out).has_value() && out.empty(), "empty round trip");
}

void a_streamed_read_delivers_bounded_chunks() {
    StreamHarness harness(4);
    expect(harness.stream("doc", {"0123456789", "abcdef"}).has_value(), "write");
    std::vector<std::size_t> sizes;
    std::string out;
    Status status = std::unexpected(StorageError{StorageErrorCode::Busy, "unset"});
    harness.store.load_stream(
        "doc",
        [&](std::string_view chunk) {
            sizes.push_back(chunk.size());
            out.append(chunk);
            return true;
        },
        {}, [&](Status s) { status = s; });
    harness.pump();
    expect(status.has_value() && out == "0123456789abcdef", "payload reassembled");
    expect((sizes == std::vector<std::size_t>{4, 4, 4, 4}), "every chunk is at most 4 bytes");
}

void a_failing_source_leaves_the_target_and_removes_the_temp() {
    StreamHarness harness;
    harness.files.put("/store/doc", "OLD");
    int calls = 0;
    const Status status = harness.stream_with([&]() -> std::expected<StreamChunk, StorageError> {
        if (++calls == 2) {
            return std::unexpected(StorageError{StorageErrorCode::Io, "source", 7});
        }
        return StreamChunk{"abc", false};
    });
    expect(!status && status.error().step == "source" && status.error().native == 7,
           "the source's error is returned unchanged");
    expect(harness.files.content_of("/store/doc") == "OLD", "target untouched");
    expect(harness.files.temp_file_count() == 0, "temp removed");
    expect(harness.store.diagnostics().temp_files_removed == 1, "removal counted");
    expect(harness.store.diagnostics().aborted_writes == 1, "abort counted");
}

void each_file_system_failure_leaves_the_old_content() {
    struct Row {
        FailStep step;
        std::string_view name;
    };
    const Row rows[] = {{FailStep::Write, "write-temp"},
                        {FailStep::Append, "append-temp"},
                        {FailStep::WriteAt, "write-header"},
                        {FailStep::Flush, "flush-temp"},
                        {FailStep::Replace, "replace"}};
    for (const Row& row : rows) {
        StreamHarness harness;
        harness.files.put("/store/doc", "OLD");
        harness.files.fail_at(row.step);
        const Status status = harness.stream("doc", {"abc", "def"});
        expect(!status && status.error().code == StorageErrorCode::Io &&
                   status.error().step == row.name,
               "the failing step is named");
        expect(harness.files.content_of("/store/doc") == "OLD", "old content survives");
        expect(harness.files.temp_file_count() == 0, "no orphan temp file");
    }
}

void cancelling_mid_stream_removes_the_temp() {
    StreamHarness harness;
    harness.files.put("/store/doc", "OLD");
    CancellationSource source;
    int calls = 0;
    const Status status = harness.stream_with(
        [&]() -> std::expected<StreamChunk, StorageError> {
            if (++calls == 2) {
                source.cancel();
            }
            return StreamChunk{"abc", false};
        },
        source.token());
    expect(!status && status.error().code == StorageErrorCode::Cancelled, "cancelled");
    expect(calls == 2, "no chunk is pulled after the cancel is observed");
    expect(harness.files.content_of("/store/doc") == "OLD" && harness.files.temp_file_count() == 0,
           "target intact, temp removed");
}

void the_stream_cap_is_enforced_before_the_chunk_is_written() {
    StreamHarness harness(4, 8);
    Status status = {};
    harness.store.save_stream(
        "doc", [] { return StreamChunk{"123456789", true}; }, {}, [&](Status s) { status = s; });
    harness.pump();
    expect(!status && status.error().code == StorageErrorCode::TooLarge, "TooLarge");
    expect(!harness.files.has_file("/store/doc") && harness.files.temp_file_count() == 0,
           "nothing left");
}

void a_file_system_without_streaming_reports_unsupported() {
    ManualIoExecutor executor;
    FakeFileSystem files; // the suite's whole-buffer fake: no append/write_at/read_at overrides
    StorageConfig config;
    config.root = "/store";
    Storage store(config, executor, files);
    Status status = {};
    store.save_stream(
        "doc", [] { return StreamChunk{"a", true}; }, {}, [&](Status s) { status = s; });
    executor.run(8);
    executor.run_completions(8);
    expect(!status && status.error().code == StorageErrorCode::Unsupported,
           "the append default reports Unsupported");
    expect(!files.has_file("/store/doc"), "no target");
}

void a_streamed_read_rejects_damage() {
    StreamHarness harness;
    expect(harness.stream("doc", {"abcdefgh"}).has_value(), "write");
    const std::string good = harness.files.content_of("/store/doc");

    std::string flipped = good;
    flipped.back() = static_cast<char>(flipped.back() ^ 0x1);
    harness.files.put("/store/flipped", flipped);
    std::string out;
    Status status = harness.read("flipped", out);
    expect(!status && status.error().step == "checksum", "a flipped byte fails the checksum");

    harness.files.put("/store/short", good.substr(0, good.size() - 2));
    out.clear();
    status = harness.read("short", out);
    expect(!status && status.error().step == "header-length" && out.empty(),
           "a truncated file fails before any chunk is delivered");

    harness.files.put("/store/foreign", std::string(40, 'x'));
    status = harness.read("foreign", out);
    expect(!status && status.error().step == "header-magic", "foreign file");

    status = harness.read("missing", out);
    expect(!status && status.error().code == StorageErrorCode::NotFound, "missing entry");
    expect(harness.store.diagnostics().corruptions == 3, "corruptions are recorded");
}

void a_sink_can_stop_the_read() {
    StreamHarness harness;
    expect(harness.stream("doc", {"abcdefghij"}).has_value(), "write");
    int deliveries = 0;
    Status status = {};
    harness.store.load_stream(
        "doc", [&](std::string_view) { return ++deliveries < 2; }, {},
        [&](Status s) { status = s; });
    harness.pump();
    expect(!status && status.error().code == StorageErrorCode::Cancelled &&
               status.error().step == "sink" && deliveries == 2,
           "stopping the sink reports Cancelled");
}

void submit_contract_matches_the_other_entry_points() {
    StreamHarness harness;
    CancellationSource source;
    source.cancel();
    expect(!harness.store.save_stream("doc", [] { return StreamChunk{}; }, source.token(), {}),
           "already cancelled is refused");
    expect(!harness.store.save_stream("../x", [] { return StreamChunk{}; }, {}, {}), "bad name");
    expect(!harness.store.save_stream("doc", {}, {}, {}), "null source");
    expect(!harness.store.load_stream("doc", {}, {}, {}), "null sink");
}

void the_real_file_system_streams() {
    namespace fs = std::filesystem;
    const fs::path root = fs::path(TESSERA_STORAGE_SCRATCH_DIR) / "stream";
    std::error_code ignored;
    fs::remove_all(root, ignored);

    auto native = tessera::hal::create_native_file_system();
    const std::string file = (root / "raw.bin").generic_string();
    expect(native->append(file, "hello ").has_value(), "append creates the file");
    expect(native->append(file, "world").has_value(), "append appends");
    expect(native->write_at(file, 0, "J").has_value(), "write_at patches in place");
    expect(!native->write_at(file, 8, "toolong").has_value(), "write_at never grows the file");
    auto middle = native->read_at(file, 2, 4);
    expect(middle && *middle == "llo ", "read_at returns the range");
    auto tail = native->read_at(file, 9, 100);
    expect(tail && *tail == "ld", "a short read marks the end");
    auto past = native->read_at(file, 50, 4);
    expect(past && past->empty(), "past the end is empty");
    expect(!native->read_at((root / "absent").generic_string(), 0, 1).has_value(), "absent");

    ManualIoExecutor executor;
    StorageConfig config;
    config.root = root.generic_string();
    config.stream_chunk_bytes = 3;
    Storage store(config, executor, *native);
    Status status = {};
    auto pieces = std::make_shared<int>(0);
    store.save_stream(
        "big",
        [pieces]() -> std::expected<StreamChunk, StorageError> {
            const int index = (*pieces)++;
            return StreamChunk{std::string(5, static_cast<char>('a' + index)), index == 2};
        },
        {}, [&](Status s) { status = s; });
    executor.run(8);
    executor.run_completions(8);
    expect(status.has_value(), "real stream write succeeds");

    std::string out;
    store.load_stream(
        "big",
        [&](std::string_view chunk) {
            out.append(chunk);
            return true;
        },
        {}, [&](Status s) { status = s; });
    executor.run(8);
    executor.run_completions(8);
    expect(status.has_value() && out == "aaaaabbbbbccccc", "real stream read round trips");
    fs::remove_all(root, ignored);
}

} // namespace

int run_stream_tests() {
    a_streamed_write_is_byte_identical_to_a_whole_buffer_save();
    an_empty_stream_is_a_valid_empty_document();
    a_streamed_read_delivers_bounded_chunks();
    a_failing_source_leaves_the_target_and_removes_the_temp();
    each_file_system_failure_leaves_the_old_content();
    cancelling_mid_stream_removes_the_temp();
    the_stream_cap_is_enforced_before_the_chunk_is_written();
    a_file_system_without_streaming_reports_unsupported();
    a_streamed_read_rejects_damage();
    a_sink_can_stop_the_read();
    submit_contract_matches_the_other_entry_points();
    the_real_file_system_streams();
    return g_failures;
}

} // namespace storage_test
