// SPDX-License-Identifier: MIT

#include "tessera/appfw/config_source.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/harness/json_value.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <utility>

namespace tessera::appfw {
namespace {

std::size_t last_separator(std::string_view path) noexcept {
    return path.find_last_of("/\\");
}

std::string base_name(std::string_view path) {
    const std::size_t at = last_separator(path);
    return std::string(at == std::string_view::npos ? path : path.substr(at + 1));
}

std::optional<std::string> scalar_text(const harness::JsonValue& value) {
    if (const auto text = value.as_string()) {
        return std::string(*text);
    }
    if (const auto flag = value.as_bool()) {
        return std::string(*flag ? "true" : "false");
    }
    if (const auto integer = value.as_integer()) {
        return std::to_string(*integer);
    }
    if (const auto number = value.as_number()) {
        // Shortest round-trip form, so "1.5" stays "1.5".
        std::array<char, 32> buffer{};
        const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), *number);
        return std::string(buffer.data(), written.ptr);
    }
    return std::nullopt;
}

// Adds the declared keys of `object` to `out`; the error names the offending key.
std::expected<void, ConfigError> flatten(const harness::JsonValue::Object& object,
                                         const std::string& prefix, const ConfigKeys& allowed,
                                         std::string_view source, ConfigValues& out) {
    for (const auto& [name, value] : object) {
        const std::string key = prefix.empty() ? name : prefix + "." + name;
        if (const auto* nested = value.as_object(); nested != nullptr && !allowed.contains(key)) {
            if (auto result = flatten(*nested, key, allowed, source, out); !result) {
                return result;
            }
            continue;
        }
        if (!allowed.contains(key)) {
            continue;
        }
        if (value.is_null()) {
            out.erase(key);
            continue;
        }
        std::optional<std::string> text = scalar_text(value);
        if (!text || text->size() > kMaxConfigValueBytes) {
            return std::unexpected(
                ConfigError{ConfigErrorCode::BadValue, std::string(source), key});
        }
        out.insert_or_assign(key, std::move(*text));
    }
    return {};
}

std::expected<void, ConfigError> merge_json(std::string_view text, const ConfigKeys& allowed,
                                            std::string_view source, ConfigValues& out) {
    const auto parsed = harness::parse_json(text);
    const auto* object = parsed ? parsed->as_object() : nullptr;
    if (object == nullptr) {
        // The parser's position is not reported: it would be the only thing derived from content.
        return std::unexpected(ConfigError{ConfigErrorCode::Malformed, std::string(source), {}});
    }
    return flatten(*object, {}, allowed, source, out);
}

ConfigError read_error(const hal::FileError& error, std::string_view source) {
    return ConfigError{error.code == hal::FileErrorCode::TooLarge ? ConfigErrorCode::TooLarge
                                                                  : ConfigErrorCode::Unreadable,
                       std::string(source),
                       {}};
}

// The directory to watch for a file: the parent, because a save by atomic rename replaces the file.
std::string parent_directory(std::string_view path) {
    const std::size_t at = last_separator(path);
    if (at == std::string_view::npos) {
        return ".";
    }
    return std::string(path.substr(0, at == 0 ? 1 : at));
}

std::optional<std::string> read_environment(const std::string& name) {
#if defined(_MSC_VER)
    char* buffer = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&buffer, &size, name.c_str()) != 0 || buffer == nullptr) {
        return std::nullopt;
    }
    std::string value(buffer);
    std::free(buffer);
    return value;
#else
    // Read once per source, and nothing in the framework writes the environment.
    const char* value = std::getenv(name.c_str()); // NOLINT(concurrency-mt-unsafe)
    return value == nullptr ? std::nullopt : std::optional<std::string>(value);
#endif
}

} // namespace

ConfigKeys::ConfigKeys(std::vector<std::string> names)
    : names_(std::move(names)) {
    std::erase_if(names_, [](const std::string& name) { return !is_valid_config_key(name); });
    std::ranges::sort(names_);
    const auto duplicates = std::ranges::unique(names_);
    names_.erase(duplicates.begin(), duplicates.end());
}

bool ConfigKeys::contains(std::string_view key) const noexcept {
    return std::binary_search(names_.begin(), names_.end(), key, std::less<>{});
}

std::string_view config_error_name(ConfigErrorCode code) noexcept {
    switch (code) {
    case ConfigErrorCode::Undeclared:
        return "undeclared";
    case ConfigErrorCode::Missing:
        return "missing";
    case ConfigErrorCode::WrongType:
        return "wrong_type";
    case ConfigErrorCode::Unreadable:
        return "unreadable";
    case ConfigErrorCode::Malformed:
        return "malformed";
    case ConfigErrorCode::BadValue:
        return "bad_value";
    case ConfigErrorCode::TooLarge:
        return "too_large";
    }
    return "unreadable";
}

std::string describe_config_error(const ConfigError& error) {
    std::string text = "source `" + error.source + "`: ";
    text += config_error_name(error.code);
    if (!error.key.empty()) {
        text += " (key `" + error.key + "`)";
    }
    return text;
}

JsonFileConfigSource::JsonFileConfigSource(hal::FileSystem& files, std::string path)
    : files_(&files),
      path_(std::move(path)),
      name_(base_name(path_)) {}

std::string JsonFileConfigSource::watch_directory() const {
    return parent_directory(path_);
}

std::expected<ConfigValues, ConfigError> JsonFileConfigSource::load(const ConfigKeys& allowed) {
    ConfigValues values;
    const hal::FileReadResult text = files_->read(path_, kMaxConfigFileBytes);
    if (!text) {
        if (text.error().code == hal::FileErrorCode::NotFound) {
            return values;
        }
        return std::unexpected(read_error(text.error(), name_));
    }
    if (auto merged = merge_json(*text, allowed, name_, values); !merged) {
        return std::unexpected(merged.error());
    }
    return values;
}

TextFileConfigSource::TextFileConfigSource(hal::FileSystem& files, std::string path,
                                           std::string key)
    : files_(&files),
      path_(std::move(path)),
      key_(std::move(key)),
      name_(base_name(path_)) {}

std::string TextFileConfigSource::watch_directory() const {
    return parent_directory(path_);
}

std::expected<ConfigValues, ConfigError> TextFileConfigSource::load(const ConfigKeys& allowed) {
    ConfigValues values;
    if (!allowed.contains(key_)) {
        return values;
    }
    hal::FileReadResult text = files_->read(path_, kMaxConfigValueBytes);
    if (!text) {
        if (text.error().code == hal::FileErrorCode::NotFound) {
            return values;
        }
        return std::unexpected(read_error(text.error(), name_));
    }
    values.emplace(key_, std::move(*text));
    return values;
}

DirectoryConfigSource::DirectoryConfigSource(hal::FileSystem& files, std::string directory)
    : files_(&files),
      directory_(std::move(directory)),
      name_(base_name(directory_)) {}

std::expected<ConfigValues, ConfigError> DirectoryConfigSource::load(const ConfigKeys& allowed) {
    ConfigValues values;
    const auto entries = files_->list(directory_);
    if (!entries) {
        if (entries.error().code == hal::FileErrorCode::NotFound) {
            return values;
        }
        return std::unexpected(read_error(entries.error(), name_));
    }
    std::size_t used = 0;
    // `list` is sorted by name, which is the documented merge order.
    for (const hal::DirEntry& entry : *entries) {
        const bool json = entry.name.ends_with(".json");
        if (!entry.is_file || entry.name.starts_with('.') ||
            (!json && !allowed.contains(entry.name))) {
            continue;
        }
        if (++used > kMaxConfigDirectoryFiles) {
            return std::unexpected(ConfigError{ConfigErrorCode::TooLarge, name_, {}});
        }
        hal::FileReadResult text = files_->read(directory_ + "/" + entry.name,
                                                json ? kMaxConfigFileBytes : kMaxConfigValueBytes);
        if (!text) {
            if (text.error().code == hal::FileErrorCode::NotFound) {
                continue; // removed since the listing; its removal signals another read
            }
            return std::unexpected(read_error(text.error(), name_));
        }
        if (json) {
            if (auto merged = merge_json(*text, allowed, name_, values); !merged) {
                return std::unexpected(merged.error());
            }
            continue;
        }
        if (text->ends_with('\n')) {
            text->pop_back();
            if (text->ends_with('\r')) {
                text->pop_back();
            }
        }
        values.insert_or_assign(entry.name, std::move(*text));
    }
    return values;
}

ProcessEnvConfigSource::ProcessEnvConfigSource(Reader reader)
    : reader_(reader ? std::move(reader) : Reader(&read_environment)) {}

std::expected<ConfigValues, ConfigError> ProcessEnvConfigSource::load(const ConfigKeys& allowed) {
    const std::lock_guard lock(mutex_);
    if (!cached_) {
        ConfigValues values;
        for (const std::string& name : allowed.names()) {
            if (std::optional<std::string> value = reader_(name)) {
                if (value->size() > kMaxConfigValueBytes) {
                    return std::unexpected(
                        ConfigError{ConfigErrorCode::BadValue, std::string("environment"), name});
                }
                values.emplace(name, std::move(*value));
            }
        }
        cached_ = std::move(values);
    }
    return *cached_;
}

MemoryConfigSource::MemoryConfigSource(ConfigValues values, ConfigLayer layer)
    : values_(std::move(values)),
      layer_(layer) {}

std::expected<ConfigValues, ConfigError> MemoryConfigSource::load(const ConfigKeys& allowed) {
    const std::lock_guard lock(mutex_);
    if (failure_) {
        return std::unexpected(ConfigError{*failure_, "memory", {}});
    }
    ConfigValues values;
    for (const auto& [key, value] : values_) {
        if (allowed.contains(key)) {
            values.emplace(key, value);
        }
    }
    return values;
}

void MemoryConfigSource::set(ConfigValues values) {
    const std::lock_guard lock(mutex_);
    values_ = std::move(values);
    failure_.reset();
}

void MemoryConfigSource::fail(ConfigErrorCode code) {
    const std::lock_guard lock(mutex_);
    failure_ = code;
}

} // namespace tessera::appfw
