// SPDX-License-Identifier: MIT
//
// The layers of `Config` (docs/specs/config-v1.md, issue #1898). A source turns one place (the
// process environment, a JSON file, a directory) into key/value strings, keeping only the keys the
// application declared. Values may be secrets: nothing here logs or formats one.

#pragma once

#include "tessera/appfw/config_key.hpp"
#include "tessera/hal/environment_registry.hpp"
#include "tessera/hal/filesystem.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

// Ordered by key, so two equal layers compare equal.
using ConfigValues = std::map<std::string, std::string, std::less<>>;

inline constexpr std::size_t kMaxConfigValueBytes = 64 * 1024;
inline constexpr std::size_t kMaxConfigFileBytes = 1024 * 1024;
inline constexpr std::size_t kMaxConfigDirectoryFiles = 256;

// The declared allowlist (`config.allowed` of tessera.json). A key outside it is never read.
class ConfigKeys {
public:
    ConfigKeys() = default;
    // Invalid names are dropped.
    explicit ConfigKeys(std::vector<std::string> names);

    [[nodiscard]] bool contains(std::string_view key) const noexcept;
    [[nodiscard]] const std::vector<std::string>& names() const noexcept {
        return names_;
    }

private:
    std::vector<std::string> names_; // sorted, unique
};

enum class ConfigErrorCode : std::uint8_t {
    Undeclared, // the key is not in the allowlist
    Missing,    // declared, but no layer sets it
    WrongType,  // the value does not parse as the asked type
    Unreadable, // a source could not be read
    Malformed,  // a file is not the documented JSON
    BadValue,   // a declared key holds an array, or a value is too large
    TooLarge,   // a file or directory is over its cap
};

[[nodiscard]] std::string_view config_error_name(ConfigErrorCode code) noexcept;

// Safe to log: a source label and a key name, never a value or file content.
struct ConfigError {
    ConfigErrorCode code = ConfigErrorCode::Unreadable;
    std::string source;
    std::string key;

    [[nodiscard]] bool operator==(const ConfigError&) const = default;
};

[[nodiscard]] std::string describe_config_error(const ConfigError& error);

// Precedence among sources, later wins. Built-in defaults and tessera.json are below both, the
// in-program override above both.
enum class ConfigLayer : std::uint8_t { Files = 0, Environment = 1 };

class ConfigSource {
public:
    virtual ~ConfigSource() = default;

    ConfigSource(const ConfigSource&) = delete;
    ConfigSource& operator=(const ConfigSource&) = delete;

    // A short label for diagnostics. Never a value.
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;
    [[nodiscard]] virtual ConfigLayer layer() const noexcept {
        return ConfigLayer::Files;
    }
    // True for a source to read again when the OS says the environment changed.
    [[nodiscard]] virtual bool follows_environment() const noexcept {
        return false;
    }
    // The directory to watch for changes, or empty for a source that cannot change.
    [[nodiscard]] virtual std::string watch_directory() const {
        return {};
    }
    // Reads the layer. Called on an I/O worker for a reload, so it blocks freely, must be
    // thread-safe and must not throw.
    [[nodiscard]] virtual std::expected<ConfigValues, ConfigError>
    load(const ConfigKeys& allowed) = 0;

protected:
    ConfigSource() = default;
};

// One JSON object. Nested objects join with '.' (`{"api":{"url":"x"}}` sets `api.url`); strings,
// numbers and booleans become strings; null leaves the key unset. A missing file is an empty layer.
class JsonFileConfigSource final : public ConfigSource {
public:
    // `files` is borrowed and must outlive every load. `path` is UTF-8 with `/` or native
    // separators.
    JsonFileConfigSource(hal::FileSystem& files, std::string path);

    [[nodiscard]] std::string_view name() const noexcept override {
        return name_;
    }
    [[nodiscard]] std::string watch_directory() const override;
    [[nodiscard]] std::expected<ConfigValues, ConfigError> load(const ConfigKeys& allowed) override;

private:
    hal::FileSystem* files_;
    std::string path_;
    std::string name_;
};

// A directory in name order: `*.json` files merge as JSON layers, every other file sets the key it
// is named after to its content (one trailing newline removed). Names starting with '.' are
// skipped. A missing directory is an empty layer.
class DirectoryConfigSource final : public ConfigSource {
public:
    DirectoryConfigSource(hal::FileSystem& files, std::string directory);

    [[nodiscard]] std::string_view name() const noexcept override {
        return name_;
    }
    [[nodiscard]] std::string watch_directory() const override {
        return directory_;
    }
    [[nodiscard]] std::expected<ConfigValues, ConfigError> load(const ConfigKeys& allowed) override;

private:
    hal::FileSystem* files_;
    std::string directory_;
    std::string name_;
};

// The process environment, read for the declared keys only. The block a process started with never
// changes; where the OS persists the environment (Windows), a later read lays over it the variables
// whose persisted value differs from the one at the first read, so what a parent process set stays.
class ProcessEnvConfigSource final : public ConfigSource {
public:
    // A test passes its own reader and registry. A null reader reads the real environment, and the
    // native registry when none is given.
    using Reader = std::function<std::optional<std::string>(const std::string& name)>;

    explicit ProcessEnvConfigSource(Reader reader = {},
                                    std::shared_ptr<hal::EnvironmentRegistry> registry = nullptr);

    [[nodiscard]] std::string_view name() const noexcept override {
        return "environment";
    }
    [[nodiscard]] ConfigLayer layer() const noexcept override {
        return ConfigLayer::Environment;
    }
    [[nodiscard]] bool follows_environment() const noexcept override {
        return registry_ != nullptr;
    }
    [[nodiscard]] std::expected<ConfigValues, ConfigError> load(const ConfigKeys& allowed) override;

private:
    Reader reader_;
    std::shared_ptr<hal::EnvironmentRegistry> registry_;
    std::mutex mutex_;
    std::optional<ConfigValues> started_;
    // The persisted value of each name at its first successful read; empty when unset there.
    std::map<std::string, std::optional<std::string>, std::less<>> baseline_;
};

// The whole content of one file as the value of one declared key, for a structured document that
// its reader parses itself but that reloads like any other setting. A missing file leaves the key
// unset; the file is at most `kMaxConfigValueBytes`.
class TextFileConfigSource final : public ConfigSource {
public:
    TextFileConfigSource(hal::FileSystem& files, std::string path, std::string key);

    [[nodiscard]] std::string_view name() const noexcept override {
        return name_;
    }
    [[nodiscard]] std::string watch_directory() const override;
    [[nodiscard]] std::expected<ConfigValues, ConfigError> load(const ConfigKeys& allowed) override;

private:
    hal::FileSystem* files_;
    std::string path_;
    std::string key_;
    std::string name_;
};

// An in-memory layer for tests and tools. `set` takes effect at the next reload.
class MemoryConfigSource final : public ConfigSource {
public:
    explicit MemoryConfigSource(ConfigValues values = {}, ConfigLayer layer = ConfigLayer::Files);

    [[nodiscard]] std::string_view name() const noexcept override {
        return "memory";
    }
    [[nodiscard]] ConfigLayer layer() const noexcept override {
        return layer_;
    }
    [[nodiscard]] std::expected<ConfigValues, ConfigError> load(const ConfigKeys& allowed) override;

    void set(ConfigValues values);
    // Makes every later load fail with `code` until `set` is called.
    void fail(ConfigErrorCode code);

private:
    std::mutex mutex_;
    ConfigValues values_;
    std::optional<ConfigErrorCode> failure_;
    ConfigLayer layer_;
};

} // namespace tessera::appfw
