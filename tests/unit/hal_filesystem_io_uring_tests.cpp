// SPDX-License-Identifier: MIT
//
// The Linux io_uring arm of cancellable file I/O (issue #1859, ADR-147 decision 2).
//
// Deterministic by construction: real files under the build-tree scratch directory, a FIFO for the
// two in-flight cancellation cases, and explicit condition-variable handshakes instead of sleeps.
// The bound `wait_for` calls are hang guards, not assertions. Every io_uring-specific case is
// skipped when the runtime probe says the kernel or seccomp policy has no io_uring; the counted
// fallback case always runs, so this suite is meaningful on a CI runner without io_uring too.

#include "filesystem_internal.hpp"
#include "io_uring_file.hpp"
#include "tessera/hal/filesystem.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstddef>
#include <expected>
#include <fcntl.h>
#include <filesystem>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace {

using tessera::hal::FileCancellation;
using tessera::hal::FileError;
using tessera::hal::FileErrorCode;
using tessera::hal::FileReadResult;
using tessera::hal::FileResult;
using tessera::hal::detail::IoUringStats;
using tessera::hal::detail::WriteMode;
using tessera::runtime::CancellationSource;
using tessera::runtime::CancelReason;
using tessera::runtime::ManualClock;
using tessera::runtime::TimerQueue;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "hal_filesystem_io_uring: " << message << "\n";
    }
    return condition;
}

// Forces the probe for one scope, then restores the automatic result even on a failing case.
class ProbeOverride {
public:
    explicit ProbeOverride(int state) {
        tessera::hal::detail::set_io_uring_probe_override_for_testing(state);
    }
    ~ProbeOverride() {
        tessera::hal::detail::set_io_uring_probe_override_for_testing(-1);
    }
    ProbeOverride(const ProbeOverride&) = delete;
    auto operator=(const ProbeOverride&) -> ProbeOverride& = delete;
};

// A `FileCancellation` whose callback is invoked explicitly by the test, which is exactly the
// contract (`callback runs on the cancelling thread`). It counts armings so a write case can wait
// for the chunk that actually blocks.
class ManualCancellation final : public FileCancellation {
public:
    ~ManualCancellation() override {
        clear_cancel_callback();
    }

    [[nodiscard]] bool cancelled() const noexcept override {
        return cancelled_.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool set_cancel_callback(void* context,
                                           void (*callback)(void*)) noexcept override {
        const std::scoped_lock lock(mutex_);
        context_ = context;
        callback_ = callback;
        {
            // `arms_` belongs to the waiter's mutex. `mutex_` cannot serve both: `cancel` holds it
            // across the callback.
            const std::scoped_lock wait_lock(wait_mutex_);
            ++arms_;
        }
        wait_cv_.notify_all();
        return true;
    }
    void clear_cancel_callback() noexcept override {
        const std::scoped_lock lock(mutex_);
        context_ = nullptr;
        callback_ = nullptr;
    }

    [[nodiscard]] bool wait_for_arms(std::size_t target, std::chrono::seconds timeout) {
        std::unique_lock lock(wait_mutex_);
        return wait_cv_.wait_for(lock, timeout, [&] { return arms_ >= target; });
    }
    std::size_t arms() const noexcept {
        const std::scoped_lock lock(wait_mutex_);
        return arms_;
    }

    // Sets the flag, then runs the armed callback under the mutex: `clear_cancel_callback` takes
    // the same mutex, so it cannot return while the callback still touches the ring.
    void cancel() {
        cancelled_.store(true, std::memory_order_release);
        const std::scoped_lock lock(mutex_);
        if (callback_ != nullptr) {
            callback_(context_);
        }
    }

private:
    std::atomic<bool> cancelled_{false};
    mutable std::mutex mutex_;
    mutable std::mutex wait_mutex_;
    std::condition_variable wait_cv_;
    void* context_ = nullptr;
    void (*callback_)(void*) = nullptr;
    std::size_t arms_ = 0;
};

std::filesystem::path scratch_root(const char* name) {
    namespace fs = std::filesystem;
    const fs::path root = fs::path(TESSERA_IO_URING_SCRATCH_DIR) / name;
    std::error_code code;
    fs::remove_all(root, code);
    fs::create_directories(root, code);
    return root;
}

void log_skip(const char* test) {
    tessera::testing::out() << "hal_filesystem_io_uring: " << test
                            << " skipped (io_uring unavailable)\n";
}

// The fallback is counted and keeps the documented semantics when the probe is forced off.
bool fallback_is_counted() {
    const ProbeOverride forced_off(0);
    namespace fs = std::filesystem;
    const fs::path root = scratch_root("fallback");
    bool ok = expect(!tessera::hal::detail::io_uring_available(),
                     "the forced probe reports io_uring unavailable");
    const IoUringStats before = tessera::hal::detail::io_uring_stats();

    auto files = tessera::hal::create_native_file_system();
    const std::string target = (root / "data").string();
    const std::string payload(2U << 20, 'f');
    ok = expect(files->write(target, payload).has_value(), "the fallback write succeeds") && ok;
    const FileReadResult read = files->read(target, payload.size());
    ok = expect(read.has_value() && *read == payload, "the fallback read round-trips") && ok;
    ok = expect(files->append(target, "tail").has_value(), "the fallback append succeeds") && ok;
    ok = expect(files->write_at(target, 0, "F").has_value(), "the fallback patch succeeds") && ok;

    const IoUringStats after = tessera::hal::detail::io_uring_stats();
    ok = expect(after.fallbacks >= before.fallbacks + 4,
                "each fallback operation increments the counter") &&
         ok;
    fs::remove_all(root);
    return ok;
}

// The ring path must preserve read/write/append/patch/no-follow semantics, not only cancel.
bool ring_roundtrip() {
    if (!tessera::hal::detail::io_uring_available()) {
        log_skip("ring_roundtrip");
        return true;
    }
    namespace fs = std::filesystem;
    const fs::path root = scratch_root("roundtrip");
    const IoUringStats before = tessera::hal::detail::io_uring_stats();
    auto files = tessera::hal::create_native_file_system();
    const std::string target = (root / "data").string();

    const std::string payload(2U << 20, 'r');
    bool ok = expect(files->write(target, payload).has_value(), "the ring write succeeds");
    const FileReadResult read = files->read(target, payload.size());
    ok = expect(read.has_value() && *read == payload, "the ring read round-trips") && ok;

    ok = expect(files->append(target, "tail").has_value(), "the ring append succeeds") && ok;
    const FileReadResult appended = files->read(target, payload.size() + 4);
    ok = expect(appended.has_value() && *appended == payload + "tail",
                "the append landed at the end") &&
         ok;

    ok = expect(files->write_at(target, 3, "PATCH").has_value(), "the ring patch succeeds") && ok;
    const FileReadResult patched = files->read_at(target, 0, 16);
    ok = expect(patched.has_value() && patched->substr(3, 5) == "PATCH",
                "the patch wrote the requested offset") &&
         ok;

    const fs::path link = root / "link";
    fs::create_symlink(target, link);
    const FileResult no_follow = files->write_no_follow(link.string(), "through");
    ok = expect(!no_follow.has_value() && no_follow.error().code == FileErrorCode::AccessDenied,
                "NoFollow still refuses a symbolic link") &&
         ok;

    const IoUringStats after = tessera::hal::detail::io_uring_stats();
    ok = expect(after.used > before.used, "the ring path handled the transfer") && ok;
    fs::remove_all(root);
    return ok;
}

// Opens a FIFO with both ends held by the test so the operation under test can open it without
// blocking and then block on the transfer itself.
struct FifoPair {
    std::filesystem::path path;
    int reader = -1;
    int writer = -1;

    ~FifoPair() {
        if (reader >= 0) {
            ::close(reader);
        }
        if (writer >= 0) {
            ::close(writer);
        }
        std::error_code code;
        std::filesystem::remove(path, code);
    }
};

[[nodiscard]] bool make_fifo(FifoPair& pair, const std::filesystem::path& root) {
    pair.path = root / "fifo";
    if (::mkfifo(pair.path.c_str(), 0600) != 0) {
        return false;
    }
    pair.reader = ::open(pair.path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (pair.reader < 0) {
        return false;
    }
    pair.writer = ::open(pair.path.c_str(), O_WRONLY | O_CLOEXEC);
    return pair.writer >= 0;
}

// A cancellation arrives while the read SQE is submitted and blocked in the kernel.
bool in_flight_read_cancellation() {
    if (!tessera::hal::detail::io_uring_available()) {
        log_skip("in_flight_read_cancellation");
        return true;
    }
    namespace fs = std::filesystem;
    const fs::path root = scratch_root("cancel-read");
    FifoPair fifo;
    if (!make_fifo(fifo, root)) {
        tessera::testing::err() << "hal_filesystem_io_uring: could not create the FIFO\n";
        return false;
    }
    ManualCancellation cancellation;
    FileReadResult result;
    std::thread worker([&] {
        result = tessera::hal::detail::platform_read_file(fifo.path.string(), 0, 64, "read",
                                                          &cancellation);
    });
    bool ok = expect(cancellation.wait_for_arms(1, std::chrono::seconds(10)),
                     "the read arms its cancellation callback");
    cancellation.cancel();
    worker.join();
    ok = expect(!result.has_value() && result.error().code == FileErrorCode::Cancelled &&
                    result.error().step == "read",
                "cancelling the submitted read reports Cancelled") &&
         ok;
    fs::remove_all(root);
    return ok;
}

// A 2 MiB write fills the 64 KiB pipe on the first chunk; the second chunk blocks and is
// cancelled while submitted. The arm count proves the second chunk was in flight.
bool in_flight_write_cancellation() {
    if (!tessera::hal::detail::io_uring_available()) {
        log_skip("in_flight_write_cancellation");
        return true;
    }
    namespace fs = std::filesystem;
    const fs::path root = scratch_root("cancel-write");
    FifoPair fifo;
    if (!make_fifo(fifo, root)) {
        tessera::testing::err() << "hal_filesystem_io_uring: could not create the FIFO\n";
        return false;
    }
    ManualCancellation cancellation;
    const std::string payload(2U << 20, 'w');
    FileResult result;
    std::thread worker([&] {
        result = tessera::hal::detail::platform_write_file(
            fifo.path.string(), payload, WriteMode::Truncate, 0, "write", &cancellation);
    });
    bool ok = expect(cancellation.wait_for_arms(2, std::chrono::seconds(10)),
                     "the blocked second write chunk is in flight");
    cancellation.cancel();
    worker.join();
    ok = expect(!result.has_value() && result.error().code == FileErrorCode::Cancelled &&
                    result.error().step == "write",
                "cancelling the submitted write reports Cancelled") &&
         ok;
    fs::remove_all(root);
    return ok;
}

// A ManualClock deadline is expressed as the same cancellation callback, so a real in-flight read
// is woken by the deadline rather than only observing the token at the next chunk.
bool deadline_cancels_in_flight_read() {
    if (!tessera::hal::detail::io_uring_available()) {
        log_skip("deadline_cancels_in_flight_read");
        return true;
    }
    namespace fs = std::filesystem;
    const fs::path root = scratch_root("deadline");
    FifoPair fifo;
    if (!make_fifo(fifo, root)) {
        tessera::testing::err() << "hal_filesystem_io_uring: could not create the FIFO\n";
        return false;
    }
    ManualClock clock;
    TimerQueue timers;
    CancellationSource source;
    ManualCancellation cancellation;
    bool ok = expect(source.cancel_after(clock, timers, 5.0), "the deadline is armed");
    // The runtime token's callback is the same one an in-flight io_uring wait registered, so firing
    // the deadline submits the async cancel.
    tessera::runtime::CancellationRegistration bridge =
        source.token().on_cancel([&] { cancellation.cancel(); });

    FileReadResult result;
    std::thread worker([&] {
        result = tessera::hal::detail::platform_read_file(fifo.path.string(), 0, 64, "read",
                                                          &cancellation);
    });
    ok = expect(cancellation.wait_for_arms(1, std::chrono::seconds(10)),
                "the read is blocked before the deadline") &&
         ok;
    clock.advance(5.0);
    ok = expect(timers.fire_due(clock.now_seconds()) == 1, "the deadline timer fires") &&
         expect(source.deadline_fired() && source.token().reason() == CancelReason::Timeout,
                "the deadline cancelled with Timeout") &&
         ok;
    worker.join();
    ok = expect(!result.has_value() && result.error().code == FileErrorCode::Cancelled &&
                    result.error().step == "read",
                "the expired deadline wakes the submitted read") &&
         ok;
    (void)bridge;
    fs::remove_all(root);
    return ok;
}

} // namespace

int main() {
    // A failed write-cancellation case can close the pipe's reader; SIGPIPE must not kill the test.
    std::signal(SIGPIPE, SIG_IGN);
    bool ok = true;
    ok = fallback_is_counted() && ok;
    ok = ring_roundtrip() && ok;
    ok = in_flight_read_cancellation() && ok;
    ok = in_flight_write_cancellation() && ok;
    ok = deadline_cancels_in_flight_read() && ok;
    if (!ok) {
        tessera::testing::err() << "hal_filesystem_io_uring: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "hal_filesystem_io_uring: ok\n";
    return 0;
}
