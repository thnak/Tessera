// SPDX-License-Identifier: MIT
//
// The one rule for a config key name (docs/specs/config-v1.md section 2), shared by the runtime and
// `tessera_codegen`, which must refuse in tessera.json what `Config` would drop.

#pragma once

#include <cstddef>
#include <string_view>

namespace tessera::appfw {

inline constexpr std::size_t kMaxConfigKeyBytes = 128;

// A key is `[A-Za-z_][A-Za-z0-9_.-]*`, at most `kMaxConfigKeyBytes`: it is also the name of the
// environment variable that sets it.
[[nodiscard]] constexpr bool is_valid_config_key(std::string_view key) noexcept {
    const auto is_alpha = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    };
    if (key.empty() || key.size() > kMaxConfigKeyBytes || !is_alpha(key.front())) {
        return false;
    }
    for (const char c : key) {
        if (!is_alpha(c) && !(c >= '0' && c <= '9') && c != '.' && c != '-') {
            return false;
        }
    }
    return true;
}

} // namespace tessera::appfw
