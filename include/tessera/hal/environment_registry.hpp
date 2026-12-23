// SPDX-License-Identifier: MIT
//
// Where the OS keeps environment variables that change while a process runs (docs/design/config.md,
// issue #1898). A running process's own environment block is never updated by Windows, so the only
// way to see a change is to read the persisted values. Which of them to apply, expansion and PATH
// joining are the caller's (`appfw::ProcessEnvConfigSource`); this seam only reads one value.

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::hal {

enum class EnvironmentScope : std::uint8_t { Machine, User };

struct EnvironmentRegistryValue {
    std::string text;    // UTF-8, references not expanded
    bool expand = false; // `%NAME%` references are meant to be expanded (REG_EXPAND_SZ)

    [[nodiscard]] bool operator==(const EnvironmentRegistryValue&) const = default;
};

// The value may be a secret, so an error carries none of it.
enum class EnvironmentRegistryError : std::uint8_t { Unreadable, TooLarge };

class EnvironmentRegistry {
public:
    virtual ~EnvironmentRegistry() = default;

    EnvironmentRegistry(const EnvironmentRegistry&) = delete;
    EnvironmentRegistry& operator=(const EnvironmentRegistry&) = delete;

    // Empty when the scope does not set `name` (names compare case-insensitively). Called on an
    // I/O worker as well as the UI thread, so it must be thread-safe and must not throw.
    [[nodiscard]] virtual std::expected<std::optional<EnvironmentRegistryValue>,
                                        EnvironmentRegistryError>
    query(EnvironmentScope scope, std::string_view name, std::size_t max_bytes) = 0;

protected:
    EnvironmentRegistry() = default;
};

// The Windows registry (`HKLM\...\Session Manager\Environment` and `HKCU\Environment`); null
// elsewhere, where a process cannot learn of an environment change at all.
[[nodiscard]] std::shared_ptr<EnvironmentRegistry> create_native_environment_registry();

} // namespace tessera::hal
