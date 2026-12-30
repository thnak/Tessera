// SPDX-License-Identifier: MIT
//
// `StateStorage`: the service behind `useStorage` and `useStorageJson` (ADR-110, issue #1527,
// docs/specs/dom-substitutes-v1.md section 10), the typed replacement for `localStorage`.
//
//   const [name, setName] = useStorage("profile.name", "");
//
// A compiled component that calls it requires this service (ADR-050 section 3.1), so the
// composition root provides one and startup validation names a component that needs it. It is a
// layer over `Storage` (atomic replace, corruption fallback, I/O worker), so:
//
//   * a read is the in-memory cache, never I/O: the component starts at its default and the stored
//     value arrives when the async load completes (a completion on the UI thread), which marks the
//     component and schedules an update;
//   * a write updates the cache at once (every component bound to the key is told, the writer
//     excepted, which is the `storage` event a browser fires to other documents) and posts one
//     atomic save; saves of one key are serialized and coalesced to the newest value, so a burst of
//     keystrokes costs at most one save in flight and one pending;
//   * a write made before the load completed wins over the load (the user's newer value is never
//     overwritten by an older stored one);
//   * a stored value a reader cannot use, or can only use in part, is copied to the entry
//     `bak.<escaped key>` before a write can replace it (ADR-154).
//
// Entries are named `state.<escaped key>` (bytes outside [A-Za-z0-9_-] become %XX), one Storage
// entry per key. A key that does not fit an entry name, or a value over the store's entry limit, is
// a counted failure, never a crash. Everything runs on the thread that drains the completion queue
// (the UI thread). Components must unmount before the service is destroyed, like every service.
//
// Platforms: the file system seam is `hal::FileSystem` (POSIX and Win32 implementations; the Wasm
// build backs it with the browser's persistent file system), so one service serves all three; the
// test seam is `FakeFileSystem` under `ManualIoExecutor` (`TestApp::files()`/`executor()`).

#pragma once

#include "tessera/appfw/service_id.hpp"
#include "tessera/appfw/state_codec.hpp"
#include "tessera/appfw/storage.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

class StateStorage {
public:
    static constexpr ServiceId kServiceId = service_id("tessera.state_storage");
    // A change another writer made, or the load result: `text` is the stored form.
    using ChangeFn = void (*)(void* context, std::string_view text);
    using Handle = std::uint32_t; // 0 is never a handle

    // `storage` is borrowed and must outlive the service.
    explicit StateStorage(Storage& storage);
    ~StateStorage();

    StateStorage(const StateStorage&) = delete;
    StateStorage& operator=(const StateStorage&) = delete;

    // Subscribes `context` to `key` and starts the load when the key was never read. Returns 0 for
    // a key that cannot be stored.
    Handle subscribe(std::string_view key, ChangeFn change, void* context);
    void unsubscribe(Handle handle) noexcept;

    // The cached text of the key of `handle`, or nullopt while unloaded or absent.
    [[nodiscard]] std::optional<std::string_view> cached(Handle handle) const;

    // Writes `text` as the value of the key of `handle`: cache, notify the other subscribers, post
    // the save.
    void write(Handle handle, std::string text);

    // The loaded value of the key of `handle` did not match the reader's type: counted once per
    // value, and copied as `keep_copy` does.
    void reject(Handle handle);
    // Copies the loaded value of the key of `handle` to its backup entry. Nothing happens once
    // this run has written the key: the cached text is then its own, not a stored one.
    void keep_copy(Handle handle);
    // A writer could not turn its value into a storable text: counted, nothing changes.
    void refuse() noexcept;

    [[nodiscard]] static std::string entry_name(std::string_view key);
    [[nodiscard]] static std::string backup_entry_name(std::string_view key);
    [[nodiscard]] static bool is_valid_key(std::string_view key) noexcept;

    [[nodiscard]] std::size_t loads_posted() const noexcept;
    [[nodiscard]] std::size_t saves_posted() const noexcept;
    // Includes the rejected values and the refused writes.
    [[nodiscard]] std::size_t failures() const noexcept;
    [[nodiscard]] std::size_t rejected() const noexcept;

    struct Impl;

private:
    std::shared_ptr<Impl> impl_;
};

// What a generated component holds per persisted state: the subscription and nothing else. RAII, so
// a component destroyed without unmount still leaves no callback behind.
class StorageSlot {
public:
    StorageSlot() = default;
    ~StorageSlot() {
        unbind();
    }
    StorageSlot(const StorageSlot&) = delete;
    StorageSlot& operator=(const StorageSlot&) = delete;

    // Idempotent for the same host. False when the key cannot be stored.
    bool bind(StateStorage& host, std::string_view key, StateStorage::ChangeFn change,
              void* context) {
        unbind();
        handle_ = host.subscribe(key, change, context);
        host_ = handle_ != 0 ? &host : nullptr;
        return handle_ != 0;
    }
    void unbind() noexcept {
        if (host_ != nullptr) {
            host_->unsubscribe(handle_);
        }
        host_ = nullptr;
        handle_ = 0;
    }
    [[nodiscard]] bool bound() const noexcept {
        return host_ != nullptr;
    }
    [[nodiscard]] std::optional<std::string_view> cached() const {
        return host_ != nullptr ? host_->cached(handle_) : std::nullopt;
    }
    void write(std::string text) {
        if (host_ != nullptr) {
            host_->write(handle_, std::move(text));
        }
    }

    void reject() {
        if (host_ != nullptr) {
            host_->reject(handle_);
        }
    }
    void keep_copy() {
        if (host_ != nullptr) {
            host_->keep_copy(handle_);
        }
    }
    void refuse() noexcept {
        if (host_ != nullptr) {
            host_->refuse();
        }
    }

private:
    StateStorage* host_ = nullptr;
    StateStorage::Handle handle_ = 0;
};

} // namespace tessera::appfw
