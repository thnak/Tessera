// SPDX-License-Identifier: MIT
//
// The file/directory change seam (docs/design/config.md, issue #1898). A watcher only says that
// something under a directory changed; it never says what, never reads a file and never runs user
// code. Its owner re-reads and compares, which is also how a lost or overflowed OS event is
// repaired: any signal means "list again".

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

namespace tessera::hal {

enum class FileWatchSignal : std::uint8_t {
    Changed,  // something in the directory was created, written, renamed or removed
    Overflow, // the OS dropped events; treat as Changed and re-list
    Lost,     // the watch is gone (directory removed or moved); the owner must poll
};

using FileWatchId = std::uint64_t;

class FileWatcher {
public:
    // Runs on the watcher thread and must only hand the signal on (post to a queue). It must not
    // call back into the watcher. False means "not accepted" (a full queue): the watcher delivers
    // the signal again shortly, so a change is not lost.
    using Sink = std::function<bool(FileWatchSignal)>;

    virtual ~FileWatcher() = default;

    FileWatcher(const FileWatcher&) = delete;
    FileWatcher& operator=(const FileWatcher&) = delete;

    // Watches the direct entries of `directory` (UTF-8, not recursive). Null when the OS cannot
    // report changes there (no such directory, a network or WSL share, no watches left): the
    // owner polls instead.
    [[nodiscard]] virtual std::optional<FileWatchId> watch(std::string_view directory,
                                                           Sink sink) = 0;

    // Idempotent. The sink is not running and will not run again once this returns.
    virtual void unwatch(FileWatchId id) = 0;

protected:
    FileWatcher() = default;
};

// inotify on Linux and Android, ReadDirectoryChangesW on Windows, and null where there is no
// backend (the web), which makes every owner poll. The watcher owns one thread, started by the
// first watch and joined by the destructor.
[[nodiscard]] std::unique_ptr<FileWatcher> create_native_file_watcher();

} // namespace tessera::hal
