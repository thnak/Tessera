// SPDX-License-Identifier: MIT

#include "tessera/appfw/settings_coalescer.hpp"

#include <expected>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tessera::appfw {

struct SettingsSaveCoalescer::Core : std::enable_shared_from_this<Core> {
    struct Pending {
        Settings values;
        runtime::CancellationToken token;
        std::vector<Storage::StatusCallback> waiters;
    };

    struct Entry {
        bool in_flight = false;
        std::vector<Storage::StatusCallback> waiters;
        std::optional<Pending> next;
    };

    using StatusResult = std::expected<void, StorageError>;

    static void deliver(std::vector<Storage::StatusCallback>& waiters, const StatusResult& result) {
        for (Storage::StatusCallback& waiter : waiters) {
            if (waiter) {
                waiter(result);
            }
        }
    }

    [[nodiscard]] static StatusResult refusal(runtime::CancellationToken token) {
        if (token.cancelled()) {
            return std::unexpected(StorageError{StorageErrorCode::Cancelled, "cancelled"});
        }
        // `Storage::save_settings` returns false for an executor refusal and for a caller-side
        // validation failure alike; the completion reports the one a UI can act on.
        return std::unexpected(StorageError{StorageErrorCode::Busy, "busy"});
    }

    // Hands one value to `Storage`; its completion submits the entry's next value. Returns true
    // when the submission was accepted.
    bool submit(const std::string& name, Pending pending) {
        Entry& entry = entries[name];
        entry.in_flight = true;
        entry.waiters = std::move(pending.waiters);

        std::weak_ptr<Core> weak = weak_from_this();
        const bool accepted = storage->save_settings(
            name, std::move(pending.values), pending.token, [weak, name](StatusResult result) {
                if (const std::shared_ptr<Core> locked = weak.lock()) {
                    locked->finish(name, std::move(result));
                }
            });
        if (accepted) {
            ++stats.submitted;
            return true;
        }

        ++stats.rejected;
        ++stats.failed;
        // Move everything out before invoking a callback: a completion may re-enter `save`.
        const StatusResult failed = refusal(pending.token);
        auto waiters = std::move(entries[name].waiters);
        entries[name].waiters.clear();
        std::optional<Pending> next = std::move(entries[name].next);
        entries[name].next.reset();
        entries[name].in_flight = false;
        if (!next) {
            entries.erase(name);
        }
        deliver(waiters, failed);
        if (next) {
            (void)submit(name, std::move(*next));
        }
        return false;
    }

    void finish(const std::string& name, StatusResult result) {
        const auto found = entries.find(name);
        if (found == entries.end()) {
            return;
        }
        Entry& entry = found->second;
        if (result) {
            ++stats.completed;
        } else {
            ++stats.failed;
        }

        // Take the waiters and the newest pending value out before running any callback; callbacks
        // may save again and rehash the map.
        auto waiters = std::move(entry.waiters);
        std::optional<Pending> next = std::move(entry.next);
        entry.waiters.clear();
        entry.next.reset();
        entry.in_flight = false;
        if (!next) {
            entries.erase(found);
        }
        if (next) {
            (void)submit(name, std::move(*next));
        }
        deliver(waiters, result);
    }

    Storage* storage = nullptr;
    Stats stats;
    std::unordered_map<std::string, Entry> entries;
};

SettingsSaveCoalescer::SettingsSaveCoalescer(Storage& storage)
    : core_(std::make_shared<Core>()) {
    core_->storage = &storage;
}

SettingsSaveCoalescer::~SettingsSaveCoalescer() = default;

bool SettingsSaveCoalescer::save(std::string name, Settings values,
                                 runtime::CancellationToken token,
                                 Storage::StatusCallback completion) {
    const auto found = core_->entries.find(name);
    if (found != core_->entries.end() && found->second.in_flight) {
        Core::Entry& entry = found->second;
        if (!entry.next) {
            entry.next.emplace();
        }
        entry.next->values = std::move(values);
        entry.next->token = std::move(token);
        if (completion) {
            entry.next->waiters.push_back(std::move(completion));
        }
        ++core_->stats.coalesced;
        return true;
    }

    Core::Pending pending;
    pending.values = std::move(values);
    pending.token = std::move(token);
    if (completion) {
        pending.waiters.push_back(std::move(completion));
    }
    return core_->submit(name, std::move(pending));
}

SettingsSaveCoalescer::Stats SettingsSaveCoalescer::stats() const {
    return core_->stats;
}

} // namespace tessera::appfw
