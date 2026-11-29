// SPDX-License-Identifier: MIT
//
// `Storage::Impl`, shared by the translation units that implement `Storage` (`storage.cpp` for the
// whole-buffer entry points, `storage_stream.cpp` for the streaming ones). It is internal: the
// public header only forward-declares it, so moving it here changes no ABI a caller sees.

#pragma once

#include "tessera/appfw/storage.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <utility>

namespace tessera::appfw {

struct Storage::Impl {
    Impl(StorageConfig in_config, runtime::IoTaskExecutor& in_executor, hal::FileSystem& in_files)
        : config(std::move(in_config)),
          executor(in_executor),
          files(in_files),
          diagnostic_capacity(config.diagnostic_capacity) {}

    // Bounded diagnostics ring (ADR-022: structured, bounded, cheap when disabled). A store may run
    // several I/O bodies at once, so recording takes the lock; that is one lock per *failure*, not
    // a per-write cost.
    void record(StorageErrorCode code, std::string entry, std::string_view step,
                std::int64_t native) {
        std::lock_guard<std::mutex> lock(diagnostics_mutex);
        if (code == StorageErrorCode::Corrupted) {
            ++diagnostics.corruptions;
        }
        ++diagnostics.recorded;
        if (diagnostic_capacity == 0 || diagnostics.entries.size() >= diagnostic_capacity) {
            ++diagnostics.dropped;
            return;
        }
        diagnostics.entries.push_back(StorageDiagnostic{code, std::move(entry), step, native});
    }

    void note_result(std::string_view step, bool succeeded) {
        std::lock_guard<std::mutex> lock(diagnostics_mutex);
        if (succeeded) {
            ++diagnostics.writes;
            return;
        }
        if (step == "cancelled" || step == "write-temp" || step == "flush-temp" ||
            step == "replace" || step == "flush-dir" || step == "append-temp" ||
            step == "write-header" || step == "source") {
            ++diagnostics.aborted_writes;
        }
    }

    void note_migration() {
        std::lock_guard<std::mutex> lock(diagnostics_mutex);
        ++diagnostics.migrations;
    }

    void note_temp_removed() {
        std::lock_guard<std::mutex> lock(diagnostics_mutex);
        ++diagnostics.temp_files_removed;
    }

    [[nodiscard]] StorageDiagnostics snapshot() const {
        std::lock_guard<std::mutex> lock(diagnostics_mutex);
        return diagnostics;
    }

    // One atomic write of an already-encoded entry. Runs on the executor.
    [[nodiscard]] std::expected<void, StorageError>
    write_entry(const std::string& name, const std::string& path, std::string_view bytes,
                const runtime::CancellationToken& token) {
        const std::uint64_t generation = next_generation.fetch_add(1, std::memory_order_relaxed);
        AtomicWriteTrace trace;
        auto result =
            atomic_replace(files, path, bytes, config.durability, token, generation, &trace);
        if (trace.temp_removed) {
            note_temp_removed();
        }
        note_result(result ? std::string_view("ok") : result.error().step, result.has_value());
        if (!result && result.error().code == StorageErrorCode::Io) {
            record(StorageErrorCode::Io, name, result.error().step, result.error().native);
        }
        return result;
    }

    StorageConfig config;
    runtime::IoTaskExecutor& executor;
    hal::FileSystem& files;
    std::atomic<std::uint64_t> next_generation{1};

    mutable std::mutex diagnostics_mutex;
    StorageDiagnostics diagnostics;
    std::size_t diagnostic_capacity = 0;
};

} // namespace tessera::appfw
