// SPDX-License-Identifier: MIT
//
// A bounded, evictable cache store (issue #411, item 2; ADR-050 section 8 "cache" class).
//
// A cache is the third storage class next to settings and documents: its entries can be recomputed,
// so the store is allowed to drop them. That permission is what a bound needs - `CacheStore` keeps
// the total size and the entry count under a configured limit by evicting the least recently used
// entry, and it is the only storage class that may delete data the caller did not ask it to.
//
//   * **Same write path.** Entries use the storage envelope and `atomic_replace`, on an
//     `IoTaskExecutor`, so a crash never leaves a torn cache file and the UI thread never does I/O.
//   * **Deterministic accounting.** "Recently used" is a logical tick the store increments on every
//     put and hit, not a wall-clock time, so eviction order is reproducible in a test and across
//     runs. Sizes are the on-disk (envelope-inclusive) bytes, so the bound is a bound on disk use.
//   * **Index in memory, truth on disk.** The index (name, size, tick) lives in the store; `scan`
//     rebuilds it from the directory after a restart (order by name, since ticks do not persist),
//     then enforces the limits. A corrupt entry found by `get` is deleted: unlike a document, a
//     cache entry is never the only copy.
//   * **The newest entry is never its own victim.** A put that does not fit alone (its envelope is
//     larger than `max_bytes` or `max_entry_bytes`) is refused at submit, not stored and evicted.
//
// Submit contract: identical to `Storage` - false means nothing started and the completion will not
// run; true means it runs exactly once.

#pragma once

#include "tessera/appfw/storage.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

// One kind's budget in a shared `CacheStore` (ADR-144, issue #1860). Kinds are named subdirectories
// of `root` ("images", "decoded-images", "pipelines", ...) so restart `scan` can attribute entries
// without a manifest. A kind is declared here; entries through the kind-aware overloads require a
// registered kind (the default, empty kind is the flat `root` layout every pre-#1860 caller uses).
struct CacheKindConfig {
    std::string kind;
    // Per-kind bounds. 0 means "no separate bound" (only the store-wide `CacheConfig` bound
    // applies).
    std::size_t max_bytes = 0;
    std::size_t max_entries = 0;
    // Largest single entry in this kind (envelope included). 0 inherits
    // `CacheConfig::max_entry_bytes`.
    std::size_t max_entry_bytes = 0;
};

// Privacy policy for one put (ADR-144). A cache is disposable and unencrypted, so entries the
// caller must not persist (`Cache-Control: no-store`, app-marked sensitive) are refused at submit:
// `put` returns false and nothing is written or replaced. A caller with an older entry removes it.
struct CacheWritePolicy {
    bool no_store = false;
    bool app_sensitive = false;
};

struct CacheConfig {
    // Directory holding the cache entries, one file per name (or `<kind>/<name>` for a kind).
    std::string root;
    // Bound on the total on-disk bytes of all entries (envelope included).
    std::size_t max_bytes = 8 * 1024 * 1024;
    // Bound on the entry count.
    std::size_t max_entries = 1024;
    // Largest single entry (envelope included). Must not exceed `max_bytes` to be admitted.
    std::size_t max_entry_bytes = 1024 * 1024;
    hal::Durability durability = hal::Durability::BestEffort;
    // Named kinds with their own budgets (ADR-144). Appended so existing aggregate initialisation
    // with the five fields above stays source-compatible.
    std::vector<CacheKindConfig> kinds;
    // Whether the files directly in `root` are entries of this store (the flat, empty-kind layout).
    // Set false when `root` is a directory the store shares with somebody else, such as an app's
    // cache root: `scan` and `clear` then never list, evict or delete a file directly in `root`,
    // and an empty-kind put/get/remove/clear is refused at submit like an unregistered kind.
    bool flat_entries = true;
};

struct CacheStats {
    std::size_t bytes = 0;
    std::size_t entries = 0;
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::uint64_t evictions = 0;
    std::uint64_t evicted_bytes = 0;
    // Evicted entries whose file could not be removed (left as an orphan until `scan` re-adopts
    // it).
    std::uint64_t evict_failures = 0;
    // Corrupt entries `get` found and deleted.
    std::uint64_t corrupt_dropped = 0;
    // Puts refused by `CacheWritePolicy` (`no-store` or app-sensitive).
    std::uint64_t privacy_refused = 0;
};

// Accounting for one kind (bytes and entries include only entries attributed to that kind).
struct CacheKindStats {
    std::size_t bytes = 0;
    std::size_t entries = 0;
};

class CacheStore {
public:
    using ValueCallback = Storage::ValueCallback;
    using StatusCallback = Storage::StatusCallback;

    // `executor` and `files` are borrowed and must outlive the store.
    CacheStore(CacheConfig config, runtime::IoTaskExecutor& executor, hal::FileSystem& files);
    ~CacheStore();

    CacheStore(const CacheStore&) = delete;
    CacheStore& operator=(const CacheStore&) = delete;

    // Stores `data` under `name` in the default (flat) kind (replacing any previous entry), then
    // evicts least-recently-used entries until the bounds hold. False for an invalid name, a
    // cancelled token, a refused privacy policy, or an entry that can never fit.
    bool put(std::string name, std::string data, runtime::CancellationToken token,
             StatusCallback completion);
    // Kind-aware put; `kind` must be a registered `CacheKindConfig` or empty for the default kind.
    // `policy` refuses the write when `no_store` or `app_sensitive` is set (returns false).
    bool put(std::string kind, std::string name, std::string data, runtime::CancellationToken token,
             StatusCallback completion, CacheWritePolicy policy = {});

    // Reads an entry and marks it most recently used. A miss is `NotFound`; a corrupt entry is
    // deleted and reported as `Corrupted`.
    bool get(std::string name, runtime::CancellationToken token, ValueCallback completion);
    bool get(std::string kind, std::string name, runtime::CancellationToken token,
             ValueCallback completion);

    // Removes an entry; absent is success.
    bool remove(std::string name, runtime::CancellationToken token, StatusCallback completion);
    bool remove(std::string kind, std::string name, runtime::CancellationToken token,
                StatusCallback completion);

    // Rebuilds the index from the directory (restart path) over the default kind and every
    // registered kind, then enforces the total and per-kind limits. Missing kind directories are
    // empty, not errors.
    bool scan(runtime::CancellationToken token, StatusCallback completion);

    // Logout / privacy clear (ADR-144): removes every entry of every kind, or one kind (empty
    // kind = the default flat kind). A missing cache directory is success.
    bool clear(runtime::CancellationToken token, StatusCallback completion);
    bool clear_kind(std::string_view kind, runtime::CancellationToken token,
                    StatusCallback completion);

    [[nodiscard]] CacheStats stats() const;
    [[nodiscard]] CacheKindStats kind_stats(std::string_view kind) const;
    // Indexed names, least recently used first. For tests and diagnostics. The no-argument form
    // returns `kind/name` for kinded entries and `name` for the default kind.
    [[nodiscard]] std::vector<std::string> names_by_recency() const;
    [[nodiscard]] std::vector<std::string> names_by_recency(std::string_view kind) const;
    [[nodiscard]] const CacheConfig& config() const noexcept;

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

} // namespace tessera::appfw
