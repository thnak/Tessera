// SPDX-License-Identifier: MIT

#include "tessera/appfw/state_storage.hpp"

#include <algorithm>
#include <expected>
#include <utility>

namespace tessera::appfw {

namespace {

constexpr std::size_t kMaxKeyBytes = 96;
constexpr std::string_view kPrefix = "state.";
// Shorter than `kPrefix`, so every valid key has a valid backup name; no state entry starts so.
constexpr std::string_view kBackupPrefix = "bak.";

} // namespace

struct StateStorage::Impl {
    struct Subscription {
        Handle handle = 0;
        ChangeFn change = nullptr;
        void* context = nullptr;
    };
    struct Entry {
        std::string key;
        std::string name;
        std::optional<std::string> value;
        bool loaded = false;
        bool loading = false;
        bool written = false; // a local write happened: a late load result must not replace it
        bool saving = false;
        bool copied = false;   // the loaded value is already in the backup entry
        bool reported = false; // the cached value is already counted as rejected
        std::optional<std::string> pending;
        std::vector<Subscription> subscriptions;
    };

    explicit Impl(Storage& store)
        : storage(&store) {}

    Entry* find_key(std::string_view key) {
        for (const auto& entry : entries) {
            if (entry->key == key) {
                return entry.get();
            }
        }
        return nullptr;
    }
    Entry* find_handle(Handle handle) {
        for (const auto& entry : entries) {
            for (const Subscription& sub : entry->subscriptions) {
                if (sub.handle == handle) {
                    return entry.get();
                }
            }
        }
        return nullptr;
    }

    void notify(Entry& entry, Handle except) {
        if (!entry.value) {
            return;
        }
        // Copy the list: a change callback may unsubscribe.
        const std::vector<Subscription> subscriptions = entry.subscriptions;
        const std::string text = *entry.value;
        for (const Subscription& sub : subscriptions) {
            if (sub.handle != except && sub.change != nullptr) {
                sub.change(sub.context, text);
            }
        }
    }

    void start_load(const std::shared_ptr<Impl>& self, Entry& entry) {
        entry.loading = true;
        ++loads;
        std::weak_ptr<Impl> weak = self;
        const std::string key = entry.key;
        const bool posted = storage->load(
            entry.name, {}, [weak, key](std::expected<StoredValue, StorageError> result) {
                const std::shared_ptr<Impl> impl = weak.lock();
                if (!impl) {
                    return;
                }
                Entry* found = impl->find_key(key);
                if (found == nullptr) {
                    return;
                }
                found->loading = false;
                found->loaded = true;
                if (!result) {
                    if (result.error().code != StorageErrorCode::NotFound) {
                        ++impl->failure_count;
                    }
                    return;
                }
                if (found->written) {
                    return;
                }
                found->value = std::move(result->data);
                impl->notify(*found, 0);
            });
        if (!posted) {
            entry.loading = false;
            entry.loaded = true;
            ++failure_count;
        }
    }

    void start_save(const std::shared_ptr<Impl>& self, Entry& entry, std::string text) {
        entry.saving = true;
        ++saves;
        std::weak_ptr<Impl> weak = self;
        const std::string key = entry.key;
        const bool posted = storage->save(entry.name, std::move(text), {},
                                          [weak, key](std::expected<void, StorageError> result) {
                                              const std::shared_ptr<Impl> impl = weak.lock();
                                              if (!impl) {
                                                  return;
                                              }
                                              Entry* found = impl->find_key(key);
                                              if (found == nullptr) {
                                                  return;
                                              }
                                              found->saving = false;
                                              if (!result) {
                                                  ++impl->failure_count;
                                              }
                                              if (found->pending) {
                                                  std::string next = std::move(*found->pending);
                                                  found->pending.reset();
                                                  impl->start_save(impl, *found, std::move(next));
                                              }
                                          });
        if (!posted) {
            entry.saving = false;
            ++failure_count;
        }
    }

    void keep_copy(const std::shared_ptr<Impl>& self, Entry& entry) {
        if (entry.written || entry.copied || !entry.value) {
            return;
        }
        entry.copied = true;
        std::weak_ptr<Impl> weak = self;
        const bool posted =
            storage->save(std::string(kBackupPrefix) + entry.name.substr(kPrefix.size()),
                          *entry.value, {}, [weak](std::expected<void, StorageError> result) {
                              const std::shared_ptr<Impl> impl = weak.lock();
                              if (impl && !result) {
                                  ++impl->failure_count;
                              }
                          });
        if (!posted) {
            ++failure_count;
        }
    }

    Storage* storage;
    std::vector<std::unique_ptr<Entry>> entries;
    Handle next_handle = 1;
    std::size_t loads = 0;
    std::size_t saves = 0;
    std::size_t failure_count = 0;
    std::size_t rejected_count = 0;
};

StateStorage::StateStorage(Storage& storage)
    : impl_(std::make_shared<Impl>(storage)) {}

StateStorage::~StateStorage() = default;

bool StateStorage::is_valid_key(std::string_view key) noexcept {
    return !key.empty() && key.size() <= kMaxKeyBytes && is_valid_entry_name(entry_name(key));
}

std::string StateStorage::entry_name(std::string_view key) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string name(kPrefix);
    for (const char raw : key) {
        const unsigned char c = static_cast<unsigned char>(raw);
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (plain) {
            name += raw;
        } else {
            name += '%';
            name += kHex[c >> 4];
            name += kHex[c & 0xF];
        }
    }
    return name;
}

std::string StateStorage::backup_entry_name(std::string_view key) {
    return std::string(kBackupPrefix) + entry_name(key).substr(kPrefix.size());
}

void StateStorage::reject(Handle handle) {
    Impl::Entry* entry = impl_->find_handle(handle);
    if (entry == nullptr) {
        return;
    }
    if (!entry->reported) {
        entry->reported = true;
        ++impl_->rejected_count;
        ++impl_->failure_count;
    }
    impl_->keep_copy(impl_, *entry);
}

void StateStorage::keep_copy(Handle handle) {
    if (Impl::Entry* entry = impl_->find_handle(handle)) {
        impl_->keep_copy(impl_, *entry);
    }
}

void StateStorage::refuse() noexcept {
    ++impl_->failure_count;
}

StateStorage::Handle StateStorage::subscribe(std::string_view key, ChangeFn change, void* context) {
    if (!is_valid_key(key)) {
        ++impl_->failure_count;
        return 0;
    }
    Impl::Entry* entry = impl_->find_key(key);
    if (entry == nullptr) {
        auto created = std::make_unique<Impl::Entry>();
        created->key = std::string(key);
        created->name = entry_name(key);
        entry = created.get();
        impl_->entries.push_back(std::move(created));
    }
    const Handle handle = impl_->next_handle++;
    entry->subscriptions.push_back({handle, change, context});
    if (!entry->loaded && !entry->loading) {
        impl_->start_load(impl_, *entry);
    }
    return handle;
}

void StateStorage::unsubscribe(Handle handle) noexcept {
    Impl::Entry* entry = impl_->find_handle(handle);
    if (entry == nullptr) {
        return;
    }
    std::erase_if(entry->subscriptions,
                  [handle](const Impl::Subscription& sub) { return sub.handle == handle; });
}

std::optional<std::string_view> StateStorage::cached(Handle handle) const {
    const Impl::Entry* entry = impl_->find_handle(handle);
    if (entry == nullptr || !entry->value) {
        return std::nullopt;
    }
    return std::string_view(*entry->value);
}

void StateStorage::write(Handle handle, std::string text) {
    Impl::Entry* entry = impl_->find_handle(handle);
    if (entry == nullptr) {
        return;
    }
    if (entry->value && *entry->value == text) {
        return; // unchanged: no notification and no save
    }
    entry->value = text;
    entry->written = true;
    entry->reported = false;
    impl_->notify(*entry, handle);
    if (entry->saving) {
        entry->pending = std::move(text);
    } else {
        impl_->start_save(impl_, *entry, std::move(text));
    }
}

std::size_t StateStorage::loads_posted() const noexcept {
    return impl_->loads;
}
std::size_t StateStorage::saves_posted() const noexcept {
    return impl_->saves;
}
std::size_t StateStorage::failures() const noexcept {
    return impl_->failure_count;
}
std::size_t StateStorage::rejected() const noexcept {
    return impl_->rejected_count;
}

} // namespace tessera::appfw
