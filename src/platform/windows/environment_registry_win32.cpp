// SPDX-License-Identifier: MIT

// The persisted environment (`hal::EnvironmentRegistry`): read-only, one value at a time, never
// enumerated, never logged.

#include "tessera/hal/environment_registry.hpp"

#include <windows.h>

#include <string>
#include <vector>

namespace tessera::hal {
namespace {

std::wstring widen(std::string_view text) {
    const int length = static_cast<int>(text.size());
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), length, nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), length, wide.data(), size);
    return wide;
}

std::string narrow(std::wstring_view text) {
    const int length = static_cast<int>(text.size());
    const int size =
        WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), length, out.data(), size, nullptr, nullptr);
    return out;
}

class Win32EnvironmentRegistry final : public EnvironmentRegistry {
public:
    std::expected<std::optional<EnvironmentRegistryValue>, EnvironmentRegistryError>
    query(EnvironmentScope scope, std::string_view name, std::size_t max_bytes) override {
        const bool machine = scope == EnvironmentScope::Machine;
        const HKEY root = machine ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
        const wchar_t* const key =
            machine ? L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"
                    : L"Environment";
        const std::wstring wide_name = widen(name);
        constexpr DWORD kFlags = RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND;
        std::vector<wchar_t> buffer(256);
        for (;;) {
            DWORD type = 0;
            DWORD bytes = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
            const LSTATUS status = RegGetValueW(root, key, wide_name.c_str(), kFlags, &type,
                                                buffer.data(), &bytes);
            // A missing value or key, or a value that is not text, is "not set".
            if (status == ERROR_FILE_NOT_FOUND || status == ERROR_UNSUPPORTED_TYPE) {
                return std::nullopt;
            }
            if (bytes > (max_bytes + 1) * sizeof(wchar_t)) {
                return std::unexpected(EnvironmentRegistryError::TooLarge);
            }
            if (status == ERROR_MORE_DATA) {
                buffer.resize(bytes / sizeof(wchar_t) + 1);
                continue;
            }
            if (status != ERROR_SUCCESS) {
                return std::unexpected(EnvironmentRegistryError::Unreadable);
            }
            // RegGetValueW guarantees the terminator.
            EnvironmentRegistryValue value{narrow(std::wstring_view(buffer.data())),
                                           type == REG_EXPAND_SZ};
            if (value.text.size() > max_bytes) {
                return std::unexpected(EnvironmentRegistryError::TooLarge);
            }
            return value;
        }
    }
};

} // namespace

std::shared_ptr<EnvironmentRegistry> create_native_environment_registry() {
    return std::make_shared<Win32EnvironmentRegistry>();
}

} // namespace tessera::hal
