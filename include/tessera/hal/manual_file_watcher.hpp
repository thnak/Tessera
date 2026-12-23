// SPDX-License-Identifier: MIT
//
// A hand-driven `FileWatcher` for tests: no thread and no OS call. `emit()` delivers a signal on
// the calling thread to every sink of a directory.

#pragma once

#include "tessera/hal/file_watcher.hpp"

#include <cstddef>
#include <map>
#include <string>
#include <utility>

namespace tessera::hal {

class ManualFileWatcher final : public FileWatcher {
public:
    ManualFileWatcher() = default;

    // While false, `watch()` answers null as a network share does.
    void set_supported(bool supported) noexcept {
        supported_ = supported;
    }

    [[nodiscard]] std::optional<FileWatchId> watch(std::string_view directory, Sink sink) override {
        if (!supported_) {
            return std::nullopt;
        }
        const FileWatchId id = ++next_;
        watches_.emplace(id, Watch{std::string(directory), std::move(sink)});
        return id;
    }

    void unwatch(FileWatchId id) override {
        watches_.erase(id);
    }

    // Returns how many sinks accepted the signal.
    std::size_t emit(std::string_view directory, FileWatchSignal signal) {
        std::size_t accepted = 0;
        for (const auto& [id, watch] : watches_) {
            if (watch.directory == directory && watch.sink(signal)) {
                ++accepted;
            }
        }
        return accepted;
    }

    [[nodiscard]] std::size_t watch_count() const noexcept {
        return watches_.size();
    }

private:
    struct Watch {
        std::string directory;
        Sink sink;
    };

    std::map<FileWatchId, Watch> watches_;
    FileWatchId next_ = 0;
    bool supported_ = true;
};

} // namespace tessera::hal
