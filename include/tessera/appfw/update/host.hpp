// SPDX-License-Identifier: MIT
//
// What the updater needs from the OS beyond `hal::FileSystem`: an inter-process lock and the
// executable bit.
#pragma once

#include "tessera/appfw/update/error.hpp"

#include <expected>
#include <memory>
#include <string>
#include <string_view>

namespace tessera::appfw::update {

class HeldLock {
public:
    HeldLock() = default;
    virtual ~HeldLock() = default;
    HeldLock(const HeldLock&) = delete;
    HeldLock& operator=(const HeldLock&) = delete;
};

class UpdateHost {
public:
    UpdateHost() = default;
    virtual ~UpdateHost() = default;
    UpdateHost(const UpdateHost&) = delete;
    UpdateHost& operator=(const UpdateHost&) = delete;

    // Exclusive and non-blocking: `Busy` when another holder has it. The parent directory exists.
    // Released when the returned object is destroyed or the process dies.
    [[nodiscard]] virtual std::expected<std::unique_ptr<HeldLock>, UpdateError>
    lock(std::string_view path) = 0;
    [[nodiscard]] virtual std::expected<void, UpdateError>
    make_executable(std::string_view path) = 0;
    // True when the install at `root` belongs to a package manager that does its own updates and
    // is read-only (AppImage, Flatpak, MSIX): the updater stays off there.
    [[nodiscard]] virtual bool managed_package(std::string_view root) {
        (void)root;
        return false;
    }
};

[[nodiscard]] std::unique_ptr<UpdateHost> native_update_host();

} // namespace tessera::appfw::update
