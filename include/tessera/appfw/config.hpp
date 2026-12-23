// SPDX-License-Identifier: MIT
//
// `Config`: the layered application settings (docs/specs/config-v1.md, docs/design/config.md,
// issue #1898). Later wins: built-in defaults, tessera.json, file and directory sources, the
// process environment, the in-program override.
//
// Three ways to read, after .NET's IOptions / IOptionsSnapshot / IOptionsMonitor:
//   * `startup()`: the snapshot of the first load, which never changes;
//   * `current()`: take it once per request or tick and read every value from that one object, so
//     a request never pairs a host from one reload with a token from another;
//   * `changed()`: a generation counter observed on the UI thread, at most once per flush.
//
// A reload is atomic and fails safe: if any source cannot be read or parsed, the last good
// snapshot stays and a diagnostic names the source. Values never reach a diagnostic.
//
// Threads: everything here is UI-thread only except `current()`, `startup()` and the snapshot.
// Reloads read on the I/O executor and apply when the completion queue is drained.

#pragma once

#include "tessera/appfw/config_source.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/service_id.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::diagnostics {
class Logger;
}
namespace tessera::hal {
class FileWatcher;
}
namespace tessera::runtime {
class Clock;
class CompletionQueue;
class IoTaskExecutor;
class TimerQueue;
} // namespace tessera::runtime

namespace tessera::appfw {

class SystemEventBridge;

// What the application declares: the allowlist, its built-in defaults and the values of its
// tessera.json `config.values` (the generated `<module>_config.hpp` carries the last and the
// allowlist). A value under an undeclared key is ignored.
struct ConfigSchema {
    ConfigKeys allowed;
    ConfigValues defaults;
    ConfigValues project;
};

// An immutable set of values. It may hold secrets, so it can be read by key but has no dump.
class ConfigSnapshot {
public:
    ConfigSnapshot(ConfigKeys allowed, ConfigValues values, std::uint64_t generation);

    [[nodiscard]] std::expected<std::string_view, ConfigErrorCode>
    get(std::string_view key) const noexcept;
    // "true"/"false"/"1"/"0".
    [[nodiscard]] std::expected<bool, ConfigErrorCode>
    get_bool(std::string_view key) const noexcept;
    [[nodiscard]] std::expected<std::int64_t, ConfigErrorCode>
    get_int(std::string_view key) const noexcept;

    // 0 is the snapshot before the first load; each published change adds one.
    [[nodiscard]] std::uint64_t generation() const noexcept {
        return generation_;
    }
    [[nodiscard]] bool same_values(const ConfigValues& values) const noexcept {
        return values_ == values;
    }

private:
    ConfigKeys allowed_;
    ConfigValues values_;
    std::uint64_t generation_ = 0;
};

struct ConfigOptions {
    // Quiet time after the last change signal before the sources are read again.
    double debounce_seconds = 0.25;
    // A source that never stays quiet is read at least this often.
    double max_delay_seconds = 2.0;
    // The re-read period where changes cannot be watched.
    double poll_seconds = 2.0;
};

// Borrowed; all must outlive the `Config`. A null `watcher` polls the watchable sources.
struct ConfigHost {
    ui::UpdateScheduler& scheduler;
    runtime::CompletionQueue& completions;
    runtime::IoTaskExecutor& io;
    runtime::TimerQueue& timers;
    runtime::Clock& clock;
    hal::FileWatcher* watcher = nullptr;
    diagnostics::Logger* logger = nullptr;
    // The app's bridge, whose `environment()` cell tells of an OS environment change. Null keeps
    // the values the process started with.
    SystemEventBridge* system_events = nullptr;
};

class Config {
public:
    static constexpr ServiceId kServiceId = service_id("tessera.config");

    // `sources` of one layer apply in the order given.
    Config(ConfigHost host, ConfigSchema schema, std::vector<std::unique_ptr<ConfigSource>> sources,
           ConfigOptions options = {});
    ~Config();

    Config(const Config&) = delete;
    Config& operator=(const Config&) = delete;

    // The startup read: synchronous (call it before the first frame), then arms the watches. A
    // source that fails contributes nothing and the first error is returned; the snapshot holds the
    // other layers. Later calls only return the current error.
    [[nodiscard]] std::expected<void, ConfigError> load();

    [[nodiscard]] std::shared_ptr<const ConfigSnapshot> startup() const;
    [[nodiscard]] std::shared_ptr<const ConfigSnapshot> current() const;
    [[nodiscard]] Observable<std::uint64_t>& changed() noexcept;

    // Reads the sources again after the debounce, off the UI thread.
    void request_reload();

    // The top layer; applies at once. Refused for an undeclared key or an oversized value.
    [[nodiscard]] std::expected<void, ConfigErrorCode> set_override(std::string_view key,
                                                                    std::string value);
    void clear_override(std::string_view key);

    // The error of the last read, empty once a read succeeds.
    [[nodiscard]] std::optional<ConfigError> last_error() const;
    // True while some watchable source is re-read on a timer instead of being watched.
    [[nodiscard]] bool polling() const noexcept;

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

} // namespace tessera::appfw
