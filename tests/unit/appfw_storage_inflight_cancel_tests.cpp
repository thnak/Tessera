// SPDX-License-Identifier: MIT
//
// Cancellable HAL file I/O and in-flight cancellation (issue #1859, ADR-147 decision 2).
// Deterministic: the fake blocks on an explicit condition variable until the cancellation callback
// fires (no sleep, no wall-clock assertion); the native chunk-fallback cases use a counting
// `FileCancellation` against the build-tree scratch directory.

#include "tessera/appfw/filesystem_fake.hpp"
#include "tessera/appfw/storage.hpp"
#include "tessera/hal/filesystem.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/runtime/worker_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using tessera::appfw::FailStep;
using tessera::appfw::FakeFileSystem;
using tessera::appfw::Storage;
using tessera::appfw::StorageConfig;
using tessera::appfw::StorageError;
using tessera::appfw::StorageErrorCode;
using tessera::appfw::StoredValue;
using tessera::hal::FileCancellation;
using tessera::hal::FileErrorCode;
using tessera::runtime::CancellationSource;
using tessera::runtime::CancelReason;
using tessera::runtime::CompletionQueue;
using tessera::runtime::ManualClock;
using tessera::runtime::ShutdownOutcome;
using tessera::runtime::TimerQueue;
using tessera::runtime::WorkerIoExecutor;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "appfw_storage_inflight_cancel: " << message << "\n";
    }
    return condition;
}

// A deterministic cancellation probe for the native chunk fallback: reports cancelled once it has
// been polled `cancel_at` times, so a bounded chunk loop sees it between chunks without a thread.
class CountingCancellation final : public FileCancellation {
public:
    explicit CountingCancellation(std::size_t cancel_at) noexcept
        : cancel_at_(cancel_at) {}
    [[nodiscard]] bool cancelled() const noexcept override {
        ++calls;
        return calls >= cancel_at_;
    }

    mutable std::size_t calls = 0;

private:
    std::size_t cancel_at_ = 1;
};

WorkerIoExecutor::Config worker_config() {
    WorkerIoExecutor::Config config;
    config.max_in_flight = 2;
    config.workers = 1;
    config.queue_capacity = 8;
    config.shutdown_deadline_seconds = 10.0;
    return config;
}

// Drains completions until `done` is true; the deadline is a hang guard, not an assertion clock.
template<typename Predicate> bool wait_for_completion(CompletionQueue& queue, Predicate done) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!done() && std::chrono::steady_clock::now() < deadline) {
        queue.run(8);
        std::this_thread::yield();
    }
    return done();
}

bool native_chunk_cancellation() {
    namespace fs = std::filesystem;
    const fs::path root = fs::path(TESSERA_STORAGE_SCRATCH_DIR) / "inflight-chunks";
    std::error_code code;
    fs::remove_all(root, code);
    fs::create_directories(root, code);
    bool ok = expect(!code, "the scratch directory was created under the build tree");
    auto files = tessera::hal::create_native_file_system();
    const std::string target = (root / "data").string();
    ok = expect(files->write(target, "seeded").has_value(), "the seed write succeeded") && ok;

    CountingCancellation already_cancelled(1);
    auto blocked_read = files->read(target, 64, &already_cancelled);
    ok =
        expect(!blocked_read.has_value() && blocked_read.error().code == FileErrorCode::Cancelled &&
                   blocked_read.error().step == "read" && already_cancelled.calls == 1,
               "a pre-cancelled read returns Cancelled before opening") &&
        ok;

    constexpr std::size_t kChunk = 1u << 20;
    const std::string payload(2 * kChunk + 17, 'x');
    CountingCancellation mid_write(4);
    const auto partial = files->write(target, payload, &mid_write);
    ok = expect(!partial.has_value() && partial.error().code == FileErrorCode::Cancelled &&
                    partial.error().step == "write" && mid_write.calls >= 4,
                "a write cancelled in the chunk loop reports Cancelled") &&
         ok;
    ok = expect(fs::file_size(target, code) > 0 && !code &&
                    fs::file_size(target, code) < payload.size(),
                "the cancelled write stopped between bounded chunks") &&
         ok;

    ok = expect(files->write(target, payload).has_value(), "the full payload write succeeds") && ok;
    CountingCancellation mid_read(4);
    const auto partial_read = files->read(target, payload.size(), &mid_read);
    ok =
        expect(!partial_read.has_value() && partial_read.error().code == FileErrorCode::Cancelled &&
                   partial_read.error().step == "read" && mid_read.calls >= 4,
               "a read cancelled in the chunk loop reports Cancelled") &&
        ok;
    CountingCancellation live(1000);
    const auto full_read = files->read(target, payload.size(), &live);
    ok = expect(full_read.has_value() && *full_read == payload, "a live token reads the payload") &&
         ok;
    fs::remove_all(root, code);
    return ok;
}

bool storage_read_blocks_until_cancelled() {
    CompletionQueue queue(64);
    WorkerIoExecutor executor(queue, worker_config());
    FakeFileSystem files;
    files.put("/store/doc", "payload");
    files.set_block_until_cancelled(FailStep::Read);
    StorageConfig config;
    config.root = "/store";
    Storage store(config, executor, files);

    CancellationSource source;
    std::expected<StoredValue, StorageError> result;
    bool invoked = false;
    const bool posted =
        store.load("doc", source.token(), [&](std::expected<StoredValue, StorageError> value) {
            result = std::move(value);
            invoked = true;
        });
    bool ok = expect(posted, "the load is posted");
    const bool blocked = files.wait_until_blocked(std::chrono::seconds(10));
    ok = expect(blocked, "the read blocks inside the file system") && ok;
    if (!blocked) {
        source.cancel();
    } else {
        const std::vector<tessera::appfw::FakeFileCall>& calls = files.calls();
        ok = expect(!calls.empty() && calls.back().step == "read" &&
                        calls.back().path == "/store/doc",
                    "the in-flight call is the read") &&
             ok;
        source.cancel();
    }
    ok = expect(wait_for_completion(queue, [&] { return invoked; }),
                "the cancelled read completes") &&
         expect(!result.has_value() && result.error().code == StorageErrorCode::Cancelled &&
                    result.error().step == "cancelled",
                "the completion reports Cancelled") &&
         expect(files.content_of("/store/doc") == "payload", "the file is unchanged") &&
         expect(executor.stats().interactive.completed == 1, "the worker completed the task") && ok;
    ok = expect(executor.shutdown() == ShutdownOutcome::Drained, "the executor drained") && ok;
    return ok;
}

bool storage_write_blocks_until_cancelled() {
    CompletionQueue queue(64);
    WorkerIoExecutor executor(queue, worker_config());
    FakeFileSystem files;
    files.put("/store/doc", "old");
    files.set_block_until_cancelled(FailStep::Write);
    StorageConfig config;
    config.root = "/store";
    Storage store(config, executor, files);

    CancellationSource source;
    std::expected<void, StorageError> result;
    bool invoked = false;
    const bool posted = store.save("doc", "replacement", source.token(),
                                   [&](std::expected<void, StorageError> status) {
                                       result = std::move(status);
                                       invoked = true;
                                   });
    bool ok = expect(posted, "the save is posted");
    const bool blocked = files.wait_until_blocked(std::chrono::seconds(10));
    ok = expect(blocked, "the temp write blocks inside the file system") && ok;
    if (!blocked) {
        source.cancel();
    } else {
        const std::vector<tessera::appfw::FakeFileCall>& calls = files.calls();
        ok = expect(!calls.empty() && calls.back().step == "write",
                    "the in-flight call is a write") &&
             ok;
        source.cancel();
    }
    ok = expect(wait_for_completion(queue, [&] { return invoked; }),
                "the cancelled write completes") &&
         expect(!result.has_value() && result.error().code == StorageErrorCode::Cancelled &&
                    result.error().step == "cancelled",
                "the write completion reports Cancelled") &&
         expect(files.content_of("/store/doc") == "old" && files.temp_file_count() == 0,
                "the target is unchanged and no temp file survives") &&
         expect(store.diagnostics().aborted_writes == 1 && store.diagnostics().writes == 0,
                "the aborted write is counted") &&
         ok;
    ok = expect(executor.shutdown() == ShutdownOutcome::Drained, "the executor drained") && ok;
    return ok;
}

bool storage_read_deadline_expiry() {
    ManualClock clock;
    TimerQueue timers;
    CompletionQueue queue(64);
    WorkerIoExecutor executor(queue, worker_config());
    FakeFileSystem files;
    files.put("/store/doc", "payload");
    files.set_block_until_cancelled(FailStep::Read);
    StorageConfig config;
    config.root = "/store";
    Storage store(config, executor, files);

    CancellationSource source;
    bool ok = expect(source.cancel_after(clock, timers, 5.0), "the deadline is armed");
    std::expected<StoredValue, StorageError> result;
    bool invoked = false;
    ok = expect(store.load("doc", source.token(),
                           [&](std::expected<StoredValue, StorageError> value) {
                               result = std::move(value);
                               invoked = true;
                           }),
                "the load is posted") &&
         ok;
    const bool blocked = files.wait_until_blocked(std::chrono::seconds(10));
    ok = expect(blocked, "the read is blocked before the deadline") && ok;
    clock.advance(5.0);
    ok = expect(timers.fire_due(clock.now_seconds()) == 1, "the deadline timer fires") &&
         expect(source.deadline_fired() && source.token().reason() == CancelReason::Timeout,
                "the deadline cancelled with Timeout") &&
         ok;
    ok = expect(wait_for_completion(queue, [&] { return invoked; }),
                "the deadline wake completes the read") &&
         expect(!result.has_value() && result.error().code == StorageErrorCode::Cancelled &&
                    result.error().step == "cancelled",
                "the expired deadline reports Cancelled") &&
         expect(files.content_of("/store/doc") == "payload", "the file is unchanged") && ok;
    ok = expect(executor.shutdown() == ShutdownOutcome::Drained, "the executor drained") && ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = native_chunk_cancellation() && ok;
    ok = storage_read_blocks_until_cancelled() && ok;
    ok = storage_write_blocks_until_cancelled() && ok;
    ok = storage_read_deadline_expiry() && ok;
    if (!ok) {
        tessera::testing::err() << "appfw_storage_inflight_cancel: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "appfw_storage_inflight_cancel: ok\n";
    return 0;
}
