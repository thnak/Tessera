// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/manifest.hpp"
#include "tessera/appfw/update/policy.hpp"

#include <cstdint>
#include <string>
#include <windows.h>

namespace tessera::appfw::update {
namespace {

enum class Value : std::uint8_t { Absent, Present, Bad };

// App ids and channels are ASCII (`valid_token`); a source path may not be.
Value read_string(HKEY key, const wchar_t* name, std::string& out) {
    wchar_t buffer[1024];
    DWORD bytes = sizeof(buffer);
    const LSTATUS status =
        ::RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, buffer, &bytes);
    if (status == ERROR_FILE_NOT_FOUND) {
        return Value::Absent;
    }
    if (status != ERROR_SUCCESS) {
        return Value::Bad;
    }
    const int size = ::WideCharToMultiByte(CP_UTF8, 0, buffer, -1, nullptr, 0, nullptr, nullptr);
    out.assign(static_cast<std::size_t>(size), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, buffer, -1, out.data(), size, nullptr, nullptr);
    out.resize(out.empty() ? 0 : out.size() - 1);
    return Value::Present;
}

Value read_flag(HKEY key, const wchar_t* name, bool& out) {
    DWORD value = 0;
    DWORD bytes = sizeof(value);
    const LSTATUS status =
        ::RegGetValueW(key, nullptr, name, RRF_RT_REG_DWORD, nullptr, &value, &bytes);
    if (status == ERROR_FILE_NOT_FOUND) {
        return Value::Absent;
    }
    out = value != 0;
    return status == ERROR_SUCCESS ? Value::Present : Value::Bad;
}

} // namespace

EnterprisePolicy system_policy(hal::FileSystem&, std::string_view app_id) {
    EnterprisePolicy policy;
    if (!valid_token(app_id)) {
        return policy;
    }
    std::wstring path = L"SOFTWARE\\Policies\\Tessera\\";
    path.append(app_id.begin(), app_id.end());
    HKEY key = nullptr;
    const LSTATUS opened = ::RegOpenKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0,
                                           KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key);
    if (opened == ERROR_FILE_NOT_FOUND) {
        return policy;
    }
    bool automatic = false;
    Value bad = Value::Bad;
    if (opened == ERROR_SUCCESS) {
        const Value off = read_flag(key, L"DisableUpdates", policy.disabled);
        const Value apply = read_flag(key, L"AutoApply", automatic);
        const Value channel = read_string(key, L"Channel", policy.channel);
        const Value source = read_string(key, L"Source", policy.source);
        ::RegCloseKey(key);
        if (apply == Value::Present) {
            policy.auto_apply = automatic;
        }
        const bool fine = off != bad && apply != bad && channel != bad && source != bad &&
                          (policy.channel.empty() || valid_token(policy.channel));
        if (fine) {
            return policy;
        }
    }
    policy = {};
    policy.disabled = true;
    policy.error = "the policy key cannot be read";
    return policy;
}

} // namespace tessera::appfw::update
