// SPDX-License-Identifier: MIT
//
// The native watcher (issue #1898) against a real directory under the build tree. It waits on a
// condition variable for the OS to report a change; the timeout only bounds a failing run.

#include "tessera/hal/file_watcher.hpp"
#include "tessera/testing/err_stream.hpp"

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>

namespace {

namespace fs = std::filesystem;
using tessera::hal::FileWatchSignal;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "hal_file_watcher: " << message << "\n";
        ++g_failures;
    }
}

struct Signals {
    std::mutex mutex;
    std::condition_variable arrived;
    int changed = 0;
    int lost = 0;
    int refusals = 0;

    bool accept(FileWatchSignal signal) {
        const std::lock_guard lock(mutex);
        if (refusals > 0) {
            --refusals;
            return false;
        }
        (signal == FileWatchSignal::Lost ? lost : changed) += 1;
        arrived.notify_all();
        return true;
    }

    // Waits for a new signal of the kind, then forgets all of them.
    bool wait(int Signals::* kind) {
        std::unique_lock lock(mutex);
        const bool got = arrived.wait_for(lock, std::chrono::seconds(10),
                                          [this, kind] { return this->*kind > 0; });
        this->*kind = 0;
        return got;
    }
};

void write_file(const fs::path& path, std::string_view text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

void reports_writes_renames_and_removal(const fs::path& root) {
    const auto watcher = tessera::hal::create_native_file_watcher();
    if (watcher == nullptr) {
        return; // no backend: owners poll
    }
    const fs::path directory = root / "watched";
    fs::create_directories(directory);
    Signals signals;
    const auto sink = [&signals](FileWatchSignal signal) { return signals.accept(signal); };

    expect(!watcher->watch((root / "absent").string(), sink), "no directory, no watch");
    const auto id = watcher->watch(directory.string(), sink);
    if (!id) {
        // A build tree on a network or WSL share is polled by design.
        tessera::testing::err() << "hal_file_watcher: unwatchable build tree, skipped\n";
        return;
    }
    write_file(directory / "a.json", "{}");
    expect(signals.wait(&Signals::changed), "a write is reported");

    write_file(root / "b.tmp", "{}");
    fs::rename(root / "b.tmp", directory / "a.json");
    expect(signals.wait(&Signals::changed), "a rename over a file is reported");

    {
        const std::lock_guard lock(signals.mutex);
        signals.changed = 0;
        signals.refusals = 2;
    }
    write_file(directory / "c.json", "{}");
    expect(signals.wait(&Signals::changed), "a refused signal is delivered again");

    fs::remove_all(directory);
    expect(signals.wait(&Signals::lost), "a removed directory reports the lost watch");
    watcher->unwatch(*id);
    watcher->unwatch(*id);
}

} // namespace

int main() {
    const fs::path root = fs::current_path() / "hal_file_watcher_scratch";
    std::error_code ignored;
    fs::remove_all(root, ignored);
    fs::create_directories(root);
    reports_writes_renames_and_removal(root);
    fs::remove_all(root, ignored);
    return g_failures == 0 ? 0 : 1;
}
