// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/host.hpp"

#include <string>
// clang-format off
#include <windows.h> // before appmodel.h, which needs its types
#include <appmodel.h>
// clang-format on

namespace tessera::appfw::update {
namespace {

class Win32Lock final : public HeldLock {
public:
    explicit Win32Lock(HANDLE handle)
        : handle_(handle) {}
    ~Win32Lock() override {
        ::CloseHandle(handle_);
    }

private:
    HANDLE handle_;
};

[[nodiscard]] std::wstring widen(std::string_view text) {
    const int length = static_cast<int>(text.size());
    const int size = ::MultiByteToWideChar(CP_UTF8, 0, text.data(), length, nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, text.data(), length, wide.data(), size);
    return wide;
}

class Win32Host final : public UpdateHost {
public:
    std::expected<std::unique_ptr<HeldLock>, UpdateError> lock(std::string_view path) override {
        // Share mode 0: a second open fails until this handle closes.
        const HANDLE handle = ::CreateFileW(widen(path).c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                                            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            const bool busy = ::GetLastError() == ERROR_SHARING_VIOLATION;
            return std::unexpected(UpdateError{busy ? UpdateErrorCode::Busy : UpdateErrorCode::Io,
                                               "lock.held", "cannot take the updater lock"});
        }
        return std::make_unique<Win32Lock>(handle);
    }

    // Windows has no executable bit.
    std::expected<void, UpdateError> make_executable(std::string_view) override {
        return {};
    }

    // An MSIX package has an identity; a plain process does not.
    bool managed_package(std::string_view) override {
        UINT32 length = 0;
        return ::GetCurrentPackageFullName(&length, nullptr) != APPMODEL_ERROR_NO_PACKAGE;
    }
};

} // namespace

std::unique_ptr<UpdateHost> native_update_host() {
    return std::make_unique<Win32Host>();
}

} // namespace tessera::appfw::update
