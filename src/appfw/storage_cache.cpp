// SPDX-License-Identifier: MIT
//
// `CacheStore` core accounting and put/get (issues #411, #1860; ADR-144). Validate on the calling
// thread, allocate one result slot, post one `IoTask`. The index is the only shared state and is
// touched under one mutex; file operations never run under it, so a slow remove cannot stall
// another body's lookup. Kinds are subdirectories (`<root>/<kind>/<name>`); the empty kind is the
// flat legacy layout at `<root>/<name>`.

#include "storage_cache_internal.hpp"
#include "storage_cancel.hpp"
#include "storage_envelope.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace tessera::appfw {
namespace {
using cache_detail::IndexEntry;
using cache_detail::Key;
using cache_detail::KindState;
using cache_detail::Victim;
using detail::from_file_error;
using detail::is_temp_name;
using detail::join_path;
} // namespace

CacheStore::Impl::Impl(CacheConfig in_config, runtime::IoTaskExecutor& in_executor,
                       hal::FileSystem& in_files)
    : config(std::move(in_config)),
      executor(in_executor),
      files(in_files) {
    for (const CacheKindConfig& entry : config.kinds) {
        if (entry.kind.empty() || !is_valid_entry_name(entry.kind)) {
            continue;
        }
        kinds.try_emplace(entry.kind, KindState{entry, 0, 0});
    }
}

bool CacheStore::Impl::accepts_kind(const std::string& kind) const {
    return kind.empty() ? config.flat_entries : kinds.contains(kind);
}

std::string CacheStore::Impl::entry_path(std::string_view kind, std::string_view name) const {
    if (kind.empty()) {
        return join_path(config.root, name);
    }
    return join_path(join_path(config.root, kind), name);
}

std::size_t CacheStore::Impl::max_entry_for(std::string_view kind) const {
    if (!kind.empty()) {
        const auto found = kinds.find(std::string(kind));
        if (found != kinds.end() && found->second.config.max_entry_bytes > 0) {
            return found->second.config.max_entry_bytes;
        }
    }
    return config.max_entry_bytes;
}

const cache_detail::KindState* CacheStore::Impl::kind_state_locked(std::string_view kind) const {
    if (kind.empty()) {
        return nullptr;
    }
    const auto found = kinds.find(std::string(kind));
    return found == kinds.end() ? nullptr : &found->second;
}

void CacheStore::Impl::add_locked(const Key& key, std::size_t entry_bytes) {
    drop_locked(key);
    index[key] = IndexEntry{entry_bytes, ++clock};
    bytes += entry_bytes;
    if (!key.first.empty()) {
        const auto found = kinds.find(key.first);
        if (found != kinds.end()) {
            found->second.bytes += entry_bytes;
            ++found->second.entries;
        }
    }
}

void CacheStore::Impl::drop_locked(const Key& key) {
    const auto found = index.find(key);
    if (found == index.end()) {
        return;
    }
    bytes -= found->second.bytes;
    if (!key.first.empty()) {
        const auto state = kinds.find(key.first);
        if (state != kinds.end()) {
            state->second.bytes -= found->second.bytes;
            --state->second.entries;
        }
    }
    index.erase(found);
}

// Drops LRU entries until the total and per-kind bounds hold. A violated kind's oldest entry is
// preferred, so one eviction can relieve both a kind bound and the total bound. Caller holds
// `mutex`; entries leave the index here and the caller removes files after unlocking.
std::vector<cache_detail::Victim> CacheStore::Impl::pick_victims(const Key* keep) {
    std::vector<Victim> victims;
    while (true) {
        const bool total_over = bytes > config.max_bytes || index.size() > config.max_entries;
        std::vector<std::string_view> over_kinds;
        for (const auto& [kind, state] : kinds) {
            const bool kind_over =
                (state.config.max_bytes > 0 && state.bytes > state.config.max_bytes) ||
                (state.config.max_entries > 0 && state.entries > state.config.max_entries);
            if (kind_over) {
                over_kinds.push_back(kind);
            }
        }
        if (!total_over && over_kinds.empty()) {
            break;
        }
        auto candidate = index.end();
        if (!over_kinds.empty()) {
            for (auto it = index.begin(); it != index.end(); ++it) {
                if (keep != nullptr && it->first == *keep) {
                    continue;
                }
                const bool in_over =
                    std::find(over_kinds.begin(), over_kinds.end(),
                              std::string_view(it->first.first)) != over_kinds.end();
                if (in_over &&
                    (candidate == index.end() || it->second.tick < candidate->second.tick)) {
                    candidate = it;
                }
            }
        }
        if (candidate == index.end()) {
            for (auto it = index.begin(); it != index.end(); ++it) {
                if (keep != nullptr && it->first == *keep) {
                    continue;
                }
                if (candidate == index.end() || it->second.tick < candidate->second.tick) {
                    candidate = it;
                }
            }
        }
        if (candidate == index.end()) {
            break;
        }
        Victim victim{candidate->first, candidate->second.bytes};
        const Key key = candidate->first;
        drop_locked(key);
        ++stats_evictions;
        stats_evicted_bytes += victim.bytes;
        victims.push_back(std::move(victim));
    }
    return victims;
}

void CacheStore::Impl::remove_victim_files(const std::vector<Victim>& victims) {
    for (const Victim& victim : victims) {
        const std::string path = entry_path(victim.key.first, victim.key.second);
        auto removed = files.remove(path);
        if (!removed && removed.error().code != hal::FileErrorCode::NotFound) {
            std::lock_guard<std::mutex> lock(mutex);
            ++evict_failures;
        }
    }
}

CacheStore::CacheStore(CacheConfig config, runtime::IoTaskExecutor& executor,
                       hal::FileSystem& files)
    : impl_(std::make_shared<Impl>(std::move(config), executor, files)) {}

CacheStore::~CacheStore() = default;

const CacheConfig& CacheStore::config() const noexcept {
    return impl_->config;
}

CacheStats CacheStore::stats() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return CacheStats{impl_->bytes,          impl_->index.size(),    impl_->hits,
                      impl_->misses,         impl_->stats_evictions, impl_->stats_evicted_bytes,
                      impl_->evict_failures, impl_->corrupt_dropped, impl_->privacy_refused};
}

CacheKindStats CacheStore::kind_stats(std::string_view kind) const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    const KindState* state = impl_->kind_state_locked(kind);
    if (state == nullptr) {
        return CacheKindStats{};
    }
    return CacheKindStats{state->bytes, state->entries};
}

std::vector<std::string> CacheStore::names_by_recency() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    std::vector<std::pair<std::uint64_t, std::string>> ordered;
    ordered.reserve(impl_->index.size());
    for (const auto& [key, entry] : impl_->index) {
        const std::string name = key.first.empty() ? key.second : key.first + "/" + key.second;
        ordered.emplace_back(entry.tick, name);
    }
    std::sort(ordered.begin(), ordered.end());
    std::vector<std::string> names;
    names.reserve(ordered.size());
    for (auto& item : ordered) {
        names.push_back(std::move(item.second));
    }
    return names;
}

std::vector<std::string> CacheStore::names_by_recency(std::string_view kind) const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    std::vector<std::pair<std::uint64_t, std::string>> ordered;
    for (const auto& [key, entry] : impl_->index) {
        if (key.first == kind) {
            ordered.emplace_back(entry.tick, key.second);
        }
    }
    std::sort(ordered.begin(), ordered.end());
    std::vector<std::string> names;
    names.reserve(ordered.size());
    for (auto& item : ordered) {
        names.push_back(std::move(item.second));
    }
    return names;
}

bool CacheStore::put(std::string name, std::string data, runtime::CancellationToken token,
                     StatusCallback completion) {
    return put(std::string(), std::move(name), std::move(data), token, std::move(completion), {});
}

bool CacheStore::put(std::string kind, std::string name, std::string data,
                     runtime::CancellationToken token, StatusCallback completion,
                     CacheWritePolicy policy) {
    std::size_t max_entry_bytes = 0;
    std::size_t kind_max_bytes = 0;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (!impl_->accepts_kind(kind)) {
            return false;
        }
        max_entry_bytes = impl_->max_entry_for(kind);
        if (const KindState* state = impl_->kind_state_locked(kind); state != nullptr) {
            kind_max_bytes = state->config.max_bytes;
        }
        if (policy.no_store || policy.app_sensitive) {
            ++impl_->privacy_refused;
            return false;
        }
    }
    if (!is_valid_entry_name(name) || token.cancelled()) {
        return false;
    }
    auto encoded =
        detail::encode_envelope(detail::EnvelopeKind::Document, 1, data, max_entry_bytes);
    if (!encoded || encoded->size() > max_entry_bytes ||
        encoded->size() > impl_->config.max_bytes ||
        (kind_max_bytes > 0 && encoded->size() > kind_max_bytes)) {
        return false;
    }
    const std::string path = impl_->entry_path(kind, name);
    const Key key{kind, name};
    auto outcome = std::make_shared<std::expected<void, StorageError>>();
    std::shared_ptr<Impl> impl = impl_;

    runtime::IoTask task;
    task.lane = runtime::IoLane::Background;
    task.work = [impl, path, key, token, encoded = std::move(*encoded), outcome] {
        if (token.cancelled()) {
            *outcome = std::unexpected(StorageError{StorageErrorCode::Cancelled, "cancelled"});
            return;
        }
        const std::uint64_t generation =
            impl->next_generation.fetch_add(1, std::memory_order_relaxed);
        *outcome =
            atomic_replace(impl->files, path, encoded, impl->config.durability, token, generation);
        if (!*outcome) {
            return;
        }
        std::vector<Victim> victims;
        {
            std::lock_guard<std::mutex> lock(impl->mutex);
            impl->add_locked(key, encoded.size());
            victims = impl->pick_victims(&key);
        }
        impl->remove_victim_files(victims);
    };
    task.completion = [outcome, completion = std::move(completion)]() mutable {
        if (completion) {
            completion(std::move(*outcome));
        }
    };
    return impl_->executor.post(std::move(task));
}

bool CacheStore::get(std::string name, runtime::CancellationToken token, ValueCallback completion) {
    return get(std::string(), std::move(name), token, std::move(completion));
}

bool CacheStore::get(std::string kind, std::string name, runtime::CancellationToken token,
                     ValueCallback completion) {
    std::size_t max_entry_bytes = 0;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (!impl_->accepts_kind(kind)) {
            return false;
        }
        max_entry_bytes = impl_->max_entry_for(kind);
    }
    if (!is_valid_entry_name(name) || token.cancelled()) {
        return false;
    }
    const std::string path = impl_->entry_path(kind, name);
    const Key key{kind, name};
    auto outcome = std::make_shared<std::expected<StoredValue, StorageError>>();
    std::shared_ptr<Impl> impl = impl_;

    runtime::IoTask task;
    task.lane = runtime::IoLane::Background;
    task.work = [impl, path, key, token, outcome, max_entry_bytes] {
        if (token.cancelled()) {
            *outcome = std::unexpected(StorageError{StorageErrorCode::Cancelled, "cancelled"});
            return;
        }
        detail::TokenFileCancellation cancellation(token);
        auto bytes =
            impl->files.read(path, max_entry_bytes + detail::kEnvelopeHeaderBytes, &cancellation);
        if (!bytes) {
            if (bytes.error().code != hal::FileErrorCode::Cancelled) {
                std::lock_guard<std::mutex> lock(impl->mutex);
                ++impl->misses;
                if (bytes.error().code == hal::FileErrorCode::NotFound) {
                    impl->drop_locked(key);
                }
            }
            *outcome = std::unexpected(from_file_error("read", bytes.error()));
            return;
        }
        auto decoded =
            detail::decode_envelope(*bytes, detail::EnvelopeKind::Document, 1, max_entry_bytes);
        if (!decoded) {
            // A cache entry is never the only copy: delete the bad one so it cannot be served or
            // keep counting against the quota.
            (void)impl->files.remove(path);
            {
                std::lock_guard<std::mutex> lock(impl->mutex);
                ++impl->misses;
                ++impl->corrupt_dropped;
                impl->drop_locked(key);
            }
            *outcome = std::unexpected(decoded.error());
            return;
        }
        {
            std::lock_guard<std::mutex> lock(impl->mutex);
            ++impl->hits;
            const auto found = impl->index.find(key);
            if (found != impl->index.end()) {
                found->second.tick = ++impl->clock;
            } else {
                // Present on disk but not indexed (written before a scan): adopt it.
                impl->index[key] = IndexEntry{bytes->size(), ++impl->clock};
                impl->bytes += bytes->size();
                if (!key.first.empty()) {
                    const auto state = impl->kinds.find(key.first);
                    if (state != impl->kinds.end()) {
                        state->second.bytes += bytes->size();
                        ++state->second.entries;
                    }
                }
            }
        }
        *outcome = StoredValue{std::move(decoded->payload), decoded->version, false};
    };
    task.completion = [outcome, completion = std::move(completion)]() mutable {
        if (completion) {
            completion(std::move(*outcome));
        }
    };
    return impl_->executor.post(std::move(task));
}

} // namespace tessera::appfw
