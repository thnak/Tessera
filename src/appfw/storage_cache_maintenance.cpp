// SPDX-License-Identifier: MIT
//
// `CacheStore` maintenance: remove, restart scan and privacy clear (issues #411, #1860; ADR-144).

#include "storage_cache_internal.hpp"

#include <algorithm>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::appfw {
namespace {
using cache_detail::IndexEntry;
using cache_detail::Key;
using cache_detail::missing_directory;
using cache_detail::Victim;
using detail::from_file_error;
using detail::is_temp_name;
using detail::join_path;
} // namespace

// Removes every file of every kind (no filter), the default flat kind (filter == ""), or one
// named kind. Files directly in the root belong to the store only with `flat_entries`. Completion
// runs once; a missing directory is success.
bool CacheStore::Impl::clear(std::shared_ptr<Impl> self, std::optional<std::string> filter,
                             runtime::CancellationToken token,
                             CacheStore::StatusCallback completion) {
    if (token.cancelled()) {
        return false;
    }
    if (filter && !accepts_kind(*filter)) {
        return false;
    }
    auto outcome = std::make_shared<std::expected<void, StorageError>>();
    runtime::IoTask task;
    task.lane = runtime::IoLane::Background;
    task.work = [impl = std::move(self), filter = std::move(filter), token, outcome] {
        if (token.cancelled()) {
            *outcome = std::unexpected(StorageError{StorageErrorCode::Cancelled, "cancelled"});
            return;
        }
        const std::string& root = impl->config.root;
        std::vector<std::pair<std::string, std::string>> directories; // (kind, dir)
        if (!filter) {
            if (impl->config.flat_entries) {
                directories.emplace_back(std::string(), root);
            }
            for (const auto& [kind, state] : impl->kinds) {
                (void)state;
                directories.emplace_back(kind, join_path(root, kind));
            }
        } else if (filter->empty()) {
            directories.emplace_back(std::string(), root);
        } else {
            directories.emplace_back(*filter, join_path(root, *filter));
        }
        std::vector<std::pair<Key, std::string>> targets;
        for (const auto& [kind, directory] : directories) {
            auto entries = impl->files.list(directory.empty() ? std::string_view(".")
                                                              : std::string_view(directory));
            if (!entries) {
                if (missing_directory(entries.error())) {
                    continue;
                }
                *outcome = std::unexpected(from_file_error("list", entries.error()));
                return;
            }
            for (const hal::DirEntry& entry : *entries) {
                if (!entry.is_file) {
                    continue;
                }
                targets.emplace_back(Key{kind, entry.name}, join_path(directory, entry.name));
            }
        }
        bool failed = false;
        StorageError first_error{};
        std::vector<Key> removed;
        for (const auto& [key, path] : targets) {
            auto result = impl->files.remove(path);
            if (!result && result.error().code != hal::FileErrorCode::NotFound) {
                if (!failed) {
                    first_error = from_file_error("remove", result.error());
                }
                failed = true;
                continue;
            }
            removed.push_back(key);
        }
        {
            std::lock_guard<std::mutex> lock(impl->mutex);
            for (const Key& key : removed) {
                impl->drop_locked(key);
            }
        }
        if (failed) {
            *outcome = std::unexpected(first_error);
        }
    };
    task.completion = [outcome, completion = std::move(completion)]() mutable {
        if (completion) {
            completion(std::move(*outcome));
        }
    };
    return executor.post(std::move(task));
}

bool CacheStore::remove(std::string name, runtime::CancellationToken token,
                        StatusCallback completion) {
    return remove(std::string(), std::move(name), token, std::move(completion));
}

bool CacheStore::remove(std::string kind, std::string name, runtime::CancellationToken token,
                        StatusCallback completion) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (!impl_->accepts_kind(kind)) {
            return false;
        }
    }
    if (!is_valid_entry_name(name) || token.cancelled()) {
        return false;
    }
    const std::string path = impl_->entry_path(kind, name);
    const Key key{kind, name};
    auto outcome = std::make_shared<std::expected<void, StorageError>>();
    std::shared_ptr<Impl> impl = impl_;

    runtime::IoTask task;
    task.lane = runtime::IoLane::Background;
    task.work = [impl, path, key, token, outcome] {
        if (token.cancelled()) {
            *outcome = std::unexpected(StorageError{StorageErrorCode::Cancelled, "cancelled"});
            return;
        }
        if (impl->files.exists(path)) {
            if (auto removed = impl->files.remove(path); !removed) {
                *outcome = std::unexpected(from_file_error("remove", removed.error()));
                return;
            }
        }
        std::lock_guard<std::mutex> lock(impl->mutex);
        impl->drop_locked(key);
    };
    task.completion = [outcome, completion = std::move(completion)]() mutable {
        if (completion) {
            completion(std::move(*outcome));
        }
    };
    return impl_->executor.post(std::move(task));
}

bool CacheStore::scan(runtime::CancellationToken token, StatusCallback completion) {
    if (token.cancelled()) {
        return false;
    }
    auto outcome = std::make_shared<std::expected<void, StorageError>>();
    std::shared_ptr<Impl> impl = impl_;

    runtime::IoTask task;
    task.lane = runtime::IoLane::Background;
    task.work = [impl, token, outcome] {
        if (token.cancelled()) {
            *outcome = std::unexpected(StorageError{StorageErrorCode::Cancelled, "cancelled"});
            return;
        }
        const std::string& root = impl->config.root;
        std::vector<std::pair<Key, std::size_t>> found;
        const auto collect = [&](const std::string& kind, const std::string& directory,
                                 bool optional) -> bool {
            auto entries = impl->files.list(directory.empty() ? std::string_view(".")
                                                              : std::string_view(directory));
            if (!entries) {
                if (optional && missing_directory(entries.error())) {
                    return true;
                }
                *outcome = std::unexpected(from_file_error("list", entries.error()));
                return false;
            }
            for (const hal::DirEntry& entry : *entries) {
                if (!entry.is_file || is_temp_name(entry.name)) {
                    continue;
                }
                found.emplace_back(Key{kind, entry.name}, static_cast<std::size_t>(entry.size));
            }
            return true;
        };
        // A shared root's own files are somebody else's: indexing them would let the bounds below
        // evict (delete) them.
        if (impl->config.flat_entries && !collect(std::string(), root, false)) {
            return;
        }
        for (const auto& [kind, state] : impl->kinds) {
            (void)state;
            if (!collect(kind, join_path(root, kind), true)) {
                return;
            }
        }
        // Name order within each kind stands in for recency: ticks do not survive a restart, and a
        // fixed order beats directory-iteration order that differs between file systems.
        std::sort(found.begin(), found.end(),
                  [](const auto& left, const auto& right) { return left.first < right.first; });
        std::vector<Victim> victims;
        {
            std::lock_guard<std::mutex> lock(impl->mutex);
            impl->index.clear();
            impl->bytes = 0;
            for (auto& [kind, state] : impl->kinds) {
                (void)kind;
                state.bytes = 0;
                state.entries = 0;
            }
            for (const auto& [key, size] : found) {
                impl->index[key] = IndexEntry{size, ++impl->clock};
                impl->bytes += size;
                if (!key.first.empty()) {
                    const auto state = impl->kinds.find(key.first);
                    if (state != impl->kinds.end()) {
                        state->second.bytes += size;
                        ++state->second.entries;
                    }
                }
            }
            victims = impl->pick_victims(nullptr);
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

bool CacheStore::clear(runtime::CancellationToken token, StatusCallback completion) {
    return impl_->clear(impl_, std::nullopt, token, std::move(completion));
}

bool CacheStore::clear_kind(std::string_view kind, runtime::CancellationToken token,
                            StatusCallback completion) {
    return impl_->clear(impl_, std::string(kind), token, std::move(completion));
}

} // namespace tessera::appfw
