// SPDX-License-Identifier: MIT

// The environment layer (docs/specs/config-v1.md section 3): the block the process started with,
// with the variables whose persisted value changed since then laid over it. Comparing against the
// start keeps what a parent process set on purpose.

#include "tessera/appfw/config_source.hpp"

#include <cctype>
#include <cstdlib>
#include <utility>

namespace tessera::appfw {
namespace {

// A reference inside a referenced value is followed this deep; a cycle stops here.
constexpr int kMaxReferenceDepth = 4;

std::optional<std::string> read_environment(const std::string& name) {
#ifdef _WIN32
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name.c_str()) != 0 || value == nullptr) {
        return std::nullopt;
    }
    std::string out(value);
    std::free(value);
    return out;
#else
    const char* value = std::getenv(name.c_str());
    return value == nullptr ? std::nullopt : std::optional<std::string>(value);
#endif
}

bool is_path(std::string_view name) noexcept {
    constexpr std::string_view kPath = "path";
    if (name.size() != kPath.size()) {
        return false;
    }
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(name[i])) != kPath[i]) {
            return false;
        }
    }
    return true;
}

using Effective = std::expected<std::optional<std::string>, hal::EnvironmentRegistryError>;

struct Resolver {
    hal::EnvironmentRegistry& registry;
    const ProcessEnvConfigSource::Reader& process;

    // What a new process would get: the user's value over the machine's, except PATH, which is the
    // machine's followed by the user's.
    Effective effective(std::string_view name, int depth) {
        const auto user = scoped(hal::EnvironmentScope::User, name, depth);
        if (!user || (*user && !is_path(name))) {
            return user;
        }
        auto machine = scoped(hal::EnvironmentScope::Machine, name, depth);
        if (!machine || !*user) {
            return machine;
        }
        if (!*machine) {
            return user;
        }
        std::string joined = std::move(**machine);
        while (joined.ends_with(';')) {
            joined.pop_back();
        }
        joined += ';';
        joined += **user;
        return std::optional<std::string>(std::move(joined));
    }

    Effective scoped(hal::EnvironmentScope scope, std::string_view name, int depth) {
        auto value = registry.query(scope, name, kMaxConfigValueBytes);
        if (!value) {
            return std::unexpected(value.error());
        }
        if (!*value) {
            return std::nullopt;
        }
        if (!(*value)->expand) {
            return std::optional<std::string>(std::move((*value)->text));
        }
        return expand((*value)->text, depth);
    }

    // `%NAME%` becomes the persisted value, else the process's; an unknown name stays as written.
    Effective expand(std::string_view text, int depth) {
        std::string out;
        std::size_t at = 0;
        while (at < text.size()) {
            const std::size_t open = text.find('%', at);
            const std::size_t close =
                open == std::string_view::npos ? open : text.find('%', open + 1);
            if (close == std::string_view::npos) {
                out += text.substr(at);
                break;
            }
            out += text.substr(at, open - at);
            const std::string_view name = text.substr(open + 1, close - open - 1);
            std::optional<std::string> found;
            if (!name.empty() && depth < kMaxReferenceDepth) {
                auto persisted = effective(name, depth + 1);
                if (!persisted) {
                    return persisted;
                }
                found = *persisted ? std::move(*persisted) : process(std::string(name));
            }
            if (found) {
                out += *found;
                at = close + 1;
            } else {
                // Keep this `%` and rescan after it: the closing one may open a reference.
                out += '%';
                at = open + 1;
            }
            if (out.size() > kMaxConfigValueBytes) {
                return std::unexpected(hal::EnvironmentRegistryError::TooLarge);
            }
        }
        return std::optional<std::string>(std::move(out));
    }
};

ConfigError environment_error(hal::EnvironmentRegistryError error, const std::string& name) {
    return ConfigError{error == hal::EnvironmentRegistryError::TooLarge ? ConfigErrorCode::BadValue
                                                                        : ConfigErrorCode::Unreadable,
                       "environment", name};
}

} // namespace

ProcessEnvConfigSource::ProcessEnvConfigSource(Reader reader,
                                               std::shared_ptr<hal::EnvironmentRegistry> registry)
    : reader_(std::move(reader)),
      registry_(std::move(registry)) {
    if (!reader_) {
        reader_ = &read_environment;
        if (!registry_) {
            registry_ = hal::create_native_environment_registry();
        }
    }
}

std::expected<ConfigValues, ConfigError> ProcessEnvConfigSource::load(const ConfigKeys& allowed) {
    const std::lock_guard lock(mutex_);
    if (!started_) {
        ConfigValues values;
        for (const std::string& name : allowed.names()) {
            if (std::optional<std::string> value = reader_(name)) {
                if (value->size() > kMaxConfigValueBytes) {
                    return std::unexpected(
                        ConfigError{ConfigErrorCode::BadValue, "environment", name});
                }
                values.emplace(name, std::move(*value));
            }
        }
        started_ = std::move(values);
    }
    ConfigValues values = *started_;
    if (!registry_) {
        return values;
    }
    Resolver resolver{*registry_, reader_};
    for (const std::string& name : allowed.names()) {
        Effective now = resolver.effective(name, 0);
        const auto baseline = baseline_.find(name);
        if (baseline == baseline_.end()) {
            // The first successful read is what later ones are compared with. A failed first read
            // costs only the live update, never the value the process started with.
            if (now) {
                baseline_.emplace(name, std::move(*now));
            }
            continue;
        }
        if (!now) {
            return std::unexpected(environment_error(now.error(), name));
        }
        if (*now == baseline->second) {
            continue;
        }
        if (*now) {
            values.insert_or_assign(name, std::move(**now));
        } else {
            values.erase(name); // deleted since the start
        }
    }
    return values;
}

} // namespace tessera::appfw
