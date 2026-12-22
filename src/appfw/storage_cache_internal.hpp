// SPDX-License-Identifier: MIT
//
// Internal shared state of `CacheStore` (ADR-144, issues #411/#1860). Split out so the
// bounded-cache operations live in separate translation units under the source-size limit; not a
// public header.

#pragma once

#include "storage_paths.hpp"
#include "tessera/appfw/storage_cache.hpp"

#include <atomic>
#include <map>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::appfw {
namespace cache_detail {

using Key = std::pair<std::string, std::string>; // (kind, name); empty kind = flat layout

struct IndexEntry {
    std::size_t bytes = 0;
    std::uint64_t tick = 0;
};

struct Victim {
    Key key;
    std::size_t bytes = 0;
};

struct KindState {
    CacheKindConfig config;
    std::size_t bytes = 0;
    std::size_t entries = 0;
};

[[nodiscard]] inline bool missing_directory(const hal::FileError& error) noexcept {
    return error.code == hal::FileErrorCode::NotFound ||
           error.code == hal::FileErrorCode::NotADirectory;
}

} // namespace cache_detail

struct CacheStore::Impl {
    Impl(CacheConfig in_config, runtime::IoTaskExecutor& in_executor, hal::FileSystem& in_files);

    // True for a registered kind, and for the empty kind when the store owns its root's files.
    // `kinds`' key set and `config` are fixed at construction, so this needs no lock.
    [[nodiscard]] bool accepts_kind(const std::string& kind) const;
    [[nodiscard]] std::string entry_path(std::string_view kind, std::string_view name) const;
    [[nodiscard]] std::size_t max_entry_for(std::string_view kind) const;
    [[nodiscard]] const cache_detail::KindState* kind_state_locked(std::string_view kind) const;
    void add_locked(const cache_detail::Key& key, std::size_t entry_bytes);
    void drop_locked(const cache_detail::Key& key);
    std::vector<cache_detail::Victim> pick_victims(const cache_detail::Key* keep);
    void remove_victim_files(const std::vector<cache_detail::Victim>& victims);
    bool clear(std::shared_ptr<Impl> self, std::optional<std::string> filter,
               runtime::CancellationToken token, CacheStore::StatusCallback completion);

    CacheConfig config;
    runtime::IoTaskExecutor& executor;
    hal::FileSystem& files;
    std::atomic<std::uint64_t> next_generation{1};

    mutable std::mutex mutex;
    std::map<cache_detail::Key, cache_detail::IndexEntry> index;
    std::map<std::string, cache_detail::KindState> kinds;
    std::size_t bytes = 0;
    std::uint64_t clock = 0;
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::uint64_t stats_evictions = 0;
    std::uint64_t stats_evicted_bytes = 0;
    std::uint64_t evict_failures = 0;
    std::uint64_t corrupt_dropped = 0;
    std::uint64_t privacy_refused = 0;
};

} // namespace tessera::appfw
