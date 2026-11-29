// SPDX-License-Identifier: MIT
//
// Persisting a generated zustand store through Storage (issue #1227, the replacement
// docs/specs/store-i18n-shims-v1.md section 3 names for `persist`).
//
//   tessera::appfw::Persist<tessera::store::PrefsStore> persist(storage, store, {.name = "prefs"});
//   persist.load();          // post once at startup, before the first frame
//
// `Persist` subscribes to the store's observable and saves the state through `Storage::save` (an
// atomic replace on the I/O worker, so the UI thread only posts) after every flush in which it
// changed; `load` reads the entry back and applies it with one `Observable::set`.
//
// What a `Store` provides (the generated class does, see emit_store.cpp): `State`, `state()` (an
// `Observable<State>&`), `kPersistVersion`, `persist_encode(const State&)` and
// `persist_decode(std::string_view body)`. A store with no persistable member still has them.
//
// The entry is `tessera-persist v<N>\n<body>` inside Storage's own envelope (checksum, atomic
// replace, corruption diagnostics). `N` is the store's data version, independent of Storage's
// `format_version`:
//
//   * older than `Options::version`: `Options::migrate(from, body)` returns the body at the current
//     version, or nothing (reported as `MigrationFailed`, defaults kept). With no hook the body is
//     decoded as is, which is right for additive changes (the field format is tolerant);
//   * newer than `Options::version`: reported as `FutureVersion`, defaults kept, and saving is
//     disabled for this run so an older build never overwrites a newer build's data;
//   * missing, corrupt or malformed: defaults kept (Storage recorded the diagnostic); saving works.
//
// Saving starts once `load` has completed, so the initial state is never written over data that is
// still being read. Everything runs on the thread that drains the completion queue (the UI
// thread); destroying a `Persist` with a load in flight is safe, the late completion is dropped.

#pragma once

#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/persist_fields.hpp"
#include "tessera/appfw/storage.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace tessera::appfw {

enum class PersistStatus : std::uint8_t {
    Loaded,          // an entry was read and applied
    NotFound,        // first launch: nothing stored yet, defaults kept
    Unreadable,      // Storage reported corruption, I/O failure or the like; defaults kept
    BadEntry,        // the entry is not a persist entry; defaults kept
    FutureVersion,   // stored by a newer build; defaults kept, saving disabled
    MigrationFailed, // the migrate hook rejected the data; defaults kept
    NotStarted,      // the load could not be posted (invalid name, executor refused)
};

// The envelope text of a persist entry. Pure, so a test and a migration can call them.
[[nodiscard]] inline std::string persist_wrap(std::uint32_t version, std::string_view body) {
    std::string out = "tessera-persist v" + std::to_string(version) + "\n";
    out += body;
    return out;
}

struct PersistEntry {
    std::uint32_t version = 0;
    std::string_view body;
};

[[nodiscard]] inline std::optional<PersistEntry> persist_unwrap(std::string_view data) {
    constexpr std::string_view kPrefix = "tessera-persist v";
    const std::size_t newline = data.find('\n');
    if (newline == std::string_view::npos || data.substr(0, kPrefix.size()) != kPrefix) {
        return std::nullopt;
    }
    const std::string_view number = data.substr(kPrefix.size(), newline - kPrefix.size());
    PersistEntry entry;
    const auto parsed =
        std::from_chars(number.data(), number.data() + number.size(), entry.version);
    if (number.empty() || parsed.ec != std::errc{} || parsed.ptr != number.data() + number.size()) {
        return std::nullopt;
    }
    entry.body = data.substr(newline + 1);
    return entry;
}

template<typename Store> class Persist {
public:
    using State = typename Store::State;
    using Migrate = std::function<std::optional<std::string>(std::uint32_t from_version,
                                                             std::string_view body)>;

    struct Options {
        // The Storage entry name (a valid entry name, no separators).
        std::string name;
        std::uint32_t version = Store::kPersistVersion;
        // Default-initialized so designated initializers may leave it out under -Wextra.
        Migrate migrate = {};
    };

    // `storage` and `store` are borrowed and must outlive this object.
    Persist(Storage& storage, Store& store, Options options)
        : storage_(&storage),
          store_(&store),
          options_(std::move(options)),
          shared_(std::make_shared<Shared>(Shared{this})),
          saved_(store.state().get()) {
        subscription_ = store.state().subscribe(&Persist::on_changed, this);
    }

    ~Persist() {
        shared_->self = nullptr;
    }
    Persist(const Persist&) = delete;
    Persist& operator=(const Persist&) = delete;

    // Posts the read. `done` runs once on the UI thread with the outcome, after the state was
    // applied; it is not called when the load could not be posted (the return value says so).
    bool load(std::function<void(PersistStatus)> done = {}) {
        auto shared = shared_;
        const bool posted = storage_->load(
            options_.name, {},
            [shared, done = std::move(done)](std::expected<StoredValue, StorageError> value) {
                if (shared->self == nullptr) {
                    return;
                }
                const PersistStatus status = shared->self->apply(value);
                if (done) {
                    done(status);
                }
            });
        if (!posted) {
            loaded_ = true; // nothing will ever arrive: do not hold saving back forever
        }
        return posted;
    }

    [[nodiscard]] bool loaded() const noexcept {
        return loaded_;
    }
    // False after a `FutureVersion` load: this run never writes the entry.
    [[nodiscard]] bool saving_enabled() const noexcept {
        return !blocked_;
    }
    [[nodiscard]] std::size_t saves_posted() const noexcept {
        return saves_posted_;
    }
    [[nodiscard]] std::size_t saves_completed() const noexcept {
        return saves_completed_;
    }
    [[nodiscard]] std::size_t saves_failed() const noexcept {
        return saves_failed_;
    }

private:
    struct Shared {
        Persist* self;
    };

    PersistStatus apply(const std::expected<StoredValue, StorageError>& value) {
        loaded_ = true;
        if (!value) {
            return value.error().code == StorageErrorCode::NotFound ? PersistStatus::NotFound
                                                                    : PersistStatus::Unreadable;
        }
        const std::optional<PersistEntry> entry = persist_unwrap(value->data);
        if (!entry) {
            return PersistStatus::BadEntry;
        }
        if (entry->version > options_.version) {
            blocked_ = true;
            return PersistStatus::FutureVersion;
        }
        std::optional<std::string> migrated;
        std::string_view body = entry->body;
        if (entry->version < options_.version && options_.migrate) {
            migrated = options_.migrate(entry->version, body);
            if (!migrated) {
                return PersistStatus::MigrationFailed;
            }
            body = *migrated;
        }
        State restored = Store::persist_decode(body);
        saved_ = restored; // the observer sees an unchanged state, so the load is not echoed back
        store_->state().set(std::move(restored));
        if (entry->version < options_.version) {
            save(saved_); // rewrite once at the current version
        }
        return PersistStatus::Loaded;
    }

    static void on_changed(void* self, const State& state) {
        auto& me = *static_cast<Persist*>(self);
        if (!me.loaded_ || me.blocked_ || state == me.saved_) {
            return;
        }
        me.saved_ = state;
        me.save(state);
    }

    void save(const State& state) {
        auto shared = shared_;
        const bool posted = storage_->save(
            options_.name, persist_wrap(options_.version, Store::persist_encode(state)), {},
            [shared](std::expected<void, StorageError> result) {
                if (shared->self == nullptr) {
                    return;
                }
                ++(result ? shared->self->saves_completed_ : shared->self->saves_failed_);
            });
        if (posted) {
            ++saves_posted_;
        } else {
            ++saves_failed_;
        }
    }

    Storage* storage_;
    Store* store_;
    Options options_;
    std::shared_ptr<Shared> shared_;
    State saved_;
    typename Observable<State>::Subscription subscription_;
    bool loaded_ = false;
    bool blocked_ = false;
    std::size_t saves_posted_ = 0;
    std::size_t saves_completed_ = 0;
    std::size_t saves_failed_ = 0;
};

} // namespace tessera::appfw
