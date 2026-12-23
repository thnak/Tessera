// SPDX-License-Identifier: MIT

#include "tessera/appfw/config.hpp"
#include "tessera/appfw/system_event_bridge.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/hal/file_watcher.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/io_task_executor.hpp"
#include "tessera/runtime/timer_queue.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <mutex>
#include <utility>

namespace tessera::appfw {
namespace {

using LayerResult = std::expected<ConfigValues, ConfigError>;

// Shared with the I/O task, so a `Config` destroyed during a read leaves the sources alive.
struct SourceSet {
    ConfigKeys allowed;
    std::vector<std::unique_ptr<ConfigSource>> sources;

    std::vector<LayerResult> load() {
        std::vector<LayerResult> layers;
        layers.reserve(sources.size());
        for (const auto& source : sources) {
            layers.push_back(source->load(allowed));
        }
        return layers;
    }
};

void overlay(ConfigValues& target, const ConfigValues& layer, const ConfigKeys& allowed) {
    for (const auto& [key, value] : layer) {
        if (allowed.contains(key)) {
            target.insert_or_assign(key, value);
        }
    }
}

} // namespace

ConfigSnapshot::ConfigSnapshot(ConfigKeys allowed, ConfigValues values, std::uint64_t generation)
    : allowed_(std::move(allowed)),
      values_(std::move(values)),
      generation_(generation) {}

std::expected<std::string_view, ConfigErrorCode>
ConfigSnapshot::get(std::string_view key) const noexcept {
    if (!allowed_.contains(key)) {
        return std::unexpected(ConfigErrorCode::Undeclared);
    }
    const auto found = values_.find(key);
    if (found == values_.end()) {
        return std::unexpected(ConfigErrorCode::Missing);
    }
    return std::string_view(found->second);
}

std::expected<bool, ConfigErrorCode> ConfigSnapshot::get_bool(std::string_view key) const noexcept {
    const auto text = get(key);
    if (!text) {
        return std::unexpected(text.error());
    }
    if (*text == "true" || *text == "1") {
        return true;
    }
    if (*text == "false" || *text == "0") {
        return false;
    }
    return std::unexpected(ConfigErrorCode::WrongType);
}

std::expected<std::int64_t, ConfigErrorCode>
ConfigSnapshot::get_int(std::string_view key) const noexcept {
    const auto text = get(key);
    if (!text) {
        return std::unexpected(text.error());
    }
    std::int64_t value = 0;
    const char* const end = text->data() + text->size();
    const auto [stop, error] = std::from_chars(text->data(), end, value);
    if (error != std::errc{} || stop != end) {
        return std::unexpected(ConfigErrorCode::WrongType);
    }
    return value;
}

struct Config::Impl : std::enable_shared_from_this<Config::Impl> {
    Impl(ConfigHost host_in, ConfigSchema schema_in, ConfigOptions options_in)
        : host(host_in),
          schema(std::move(schema_in)),
          options(options_in),
          set(std::make_shared<SourceSet>()),
          generation(host.scheduler, 0) {
        set->allowed = schema.allowed;
        snapshot = std::make_shared<const ConfigSnapshot>(schema.allowed, ConfigValues{}, 0);
        first = snapshot;
    }

    ConfigHost host;
    ConfigSchema schema;
    ConfigOptions options;
    std::shared_ptr<SourceSet> set;
    std::vector<ConfigValues> layers; // the last good read, one per source
    ConfigValues overrides;
    std::optional<ConfigError> error;
    Observable<std::uint64_t> generation;

    mutable std::mutex snapshot_mutex;
    std::shared_ptr<const ConfigSnapshot> snapshot;
    std::shared_ptr<const ConfigSnapshot> first;

    // One entry per watched directory.
    struct Watch {
        std::string directory;
        std::optional<hal::FileWatchId> id;
    };
    std::vector<Watch> watches;
    Observable<TypedSystemEventBatch>::Subscription environment;
    // Set by the watcher thread, cleared by the completion it posted: one post per burst.
    std::atomic<bool> signalled{false};
    std::atomic<bool> lost{false};

    std::optional<runtime::TimerId> debounce;
    std::optional<runtime::TimerId> poll;
    double burst_started = 0.0;
    std::uint64_t requested = 0; // reads started
    std::uint64_t applied = 0;   // newest read applied
    bool loaded = false;

    void publish() {
        ConfigValues merged;
        overlay(merged, schema.defaults, schema.allowed);
        overlay(merged, schema.project, schema.allowed);
        for (const ConfigValues& layer : layers) {
            overlay(merged, layer, schema.allowed);
        }
        overlay(merged, overrides, schema.allowed);
        if (snapshot->generation() != 0 && snapshot->same_values(merged)) {
            return; // a touch, or a change in a key nobody declared
        }
        auto next = std::make_shared<const ConfigSnapshot>(schema.allowed, std::move(merged),
                                                           snapshot->generation() + 1);
        const std::uint64_t number = next->generation();
        {
            const std::lock_guard lock(snapshot_mutex);
            snapshot = std::move(next);
        }
        generation.set(number);
    }

    void report(const ConfigError& failure, bool kept) {
        // Once per distinct failure: polling would otherwise repeat it every period.
        if (error == failure) {
            return;
        }
        error = failure;
        if (host.logger != nullptr) {
            std::string message = "config: " + describe_config_error(failure);
            message += kept ? "; keeping the last good values" : "; layer ignored";
            host.logger->log(diagnostics::LogLevel::Warn, diagnostics::LogCategory::App,
                             std::move(message));
        }
    }

    // A reload applies every layer or none.
    void apply(std::vector<LayerResult> results) {
        for (const LayerResult& result : results) {
            if (!result) {
                report(result.error(), true);
                return;
            }
        }
        for (std::size_t index = 0; index < results.size(); ++index) {
            layers[index] = std::move(*results[index]);
        }
        error.reset();
        publish();
    }

    void start_read() {
        const std::uint64_t sequence = ++requested;
        auto results = std::make_shared<std::vector<LayerResult>>();
        runtime::IoTask task;
        task.work = [sources = set, results] { *results = sources->load(); };
        task.completion = [weak = weak_from_this(), results, sequence] {
            // An older read finishing late must not overwrite a newer one.
            if (auto self = weak.lock(); self && sequence > self->applied) {
                self->applied = sequence;
                self->apply(std::move(*results));
            }
        };
        task.lane = runtime::IoLane::Background;
        if (!host.io.post(std::move(task))) {
            schedule_reload(); // the executor is full; try again after the debounce
        }
    }

    void schedule_reload() {
        const double now = host.clock.now_seconds();
        if (debounce) {
            host.timers.cancel(*debounce);
        } else {
            burst_started = now;
        }
        const double deadline = std::min(now + std::max(options.debounce_seconds, 0.0),
                                         burst_started + std::max(options.max_delay_seconds, 0.0));
        debounce = host.timers.schedule_one_shot(deadline, [weak = weak_from_this()] {
            if (auto self = weak.lock()) {
                self->debounce.reset();
                self->start_read();
            }
        });
        if (!debounce) {
            report(ConfigError{ConfigErrorCode::Unreadable, "timer queue", {}}, true);
        }
    }

    void start_polling() {
        if (poll || !(options.poll_seconds > 0.0)) {
            return;
        }
        poll = host.timers.schedule_periodic(host.clock.now_seconds() + options.poll_seconds,
                                             options.poll_seconds, [weak = weak_from_this()] {
                                                 if (auto self = weak.lock()) {
                                                     self->start_read();
                                                 }
                                             });
    }

    void on_signal() {
        signalled.store(false);
        if (lost.exchange(false)) {
            // A removed directory may come back; only a timer can notice that.
            start_polling();
        }
        schedule_reload();
    }

    void arm_watches() {
        if (host.system_events != nullptr &&
            std::ranges::any_of(set->sources,
                                [](const auto& source) { return source->follows_environment(); })) {
            // Raw `this`: `stop` unsubscribes. The read itself is debounced and off this thread.
            environment = host.system_events->environment().subscribe(
                [](void* context, const TypedSystemEventBatch&) {
                    static_cast<Impl*>(context)->schedule_reload();
                },
                this);
        }
        for (const auto& source : set->sources) {
            std::string directory = source->watch_directory();
            if (directory.empty() || std::ranges::any_of(watches, [&](const Watch& watch) {
                    return watch.directory == directory;
                })) {
                continue;
            }
            std::optional<hal::FileWatchId> id;
            if (host.watcher != nullptr) {
                // Raw `this`: the destructor unwatches, which waits for a running sink.
                id = host.watcher->watch(
                    directory, [this, weak = weak_from_this(),
                                queue = &host.completions](hal::FileWatchSignal signal) {
                        if (signal == hal::FileWatchSignal::Lost) {
                            lost.store(true);
                        } else if (signalled.load()) {
                            return true; // already on its way
                        }
                        signalled.store(true);
                        const bool posted =
                            queue->post(runtime::CompletionPriority::Background, [weak] {
                                if (auto self = weak.lock()) {
                                    self->on_signal();
                                }
                            });
                        if (!posted) {
                            signalled.store(false);
                        }
                        return posted;
                    });
            }
            if (!id) {
                start_polling();
            }
            watches.push_back({std::move(directory), id});
        }
    }

    void stop() {
        environment.unsubscribe();
        for (const Watch& watch : watches) {
            if (watch.id) {
                host.watcher->unwatch(*watch.id);
            }
        }
        watches.clear();
        if (debounce) {
            host.timers.cancel(*debounce);
        }
        if (poll) {
            host.timers.cancel(*poll);
        }
    }
};

Config::Config(ConfigHost host, ConfigSchema schema,
               std::vector<std::unique_ptr<ConfigSource>> sources, ConfigOptions options)
    : impl_(std::make_shared<Impl>(host, std::move(schema), options)) {
    std::erase(sources, nullptr);
    std::ranges::stable_sort(sources, {}, [](const auto& source) { return source->layer(); });
    impl_->layers.resize(sources.size());
    impl_->set->sources = std::move(sources);
}

Config::~Config() {
    impl_->stop();
}

std::expected<void, ConfigError> Config::load() {
    Impl& impl = *impl_;
    if (!impl.loaded) {
        impl.loaded = true;
        std::vector<LayerResult> results = impl.set->load();
        std::optional<ConfigError> first_error;
        for (std::size_t index = 0; index < results.size(); ++index) {
            if (results[index]) {
                impl.layers[index] = std::move(*results[index]);
                continue;
            }
            impl.report(results[index].error(), false);
            if (!first_error) {
                first_error = results[index].error();
            }
        }
        impl.error = first_error;
        impl.publish();
        impl.first = impl.snapshot;
        impl.arm_watches();
    }
    if (impl.error) {
        return std::unexpected(*impl.error);
    }
    return {};
}

std::shared_ptr<const ConfigSnapshot> Config::startup() const {
    const std::lock_guard lock(impl_->snapshot_mutex);
    return impl_->first;
}

std::shared_ptr<const ConfigSnapshot> Config::current() const {
    const std::lock_guard lock(impl_->snapshot_mutex);
    return impl_->snapshot;
}

Observable<std::uint64_t>& Config::changed() noexcept {
    return impl_->generation;
}

void Config::request_reload() {
    impl_->schedule_reload();
}

std::expected<void, ConfigErrorCode> Config::set_override(std::string_view key, std::string value) {
    if (!impl_->schema.allowed.contains(key)) {
        return std::unexpected(ConfigErrorCode::Undeclared);
    }
    if (value.size() > kMaxConfigValueBytes) {
        return std::unexpected(ConfigErrorCode::BadValue);
    }
    impl_->overrides.insert_or_assign(std::string(key), std::move(value));
    impl_->publish();
    return {};
}

void Config::clear_override(std::string_view key) {
    const auto found = impl_->overrides.find(key);
    if (found != impl_->overrides.end()) {
        impl_->overrides.erase(found);
        impl_->publish();
    }
}

std::optional<ConfigError> Config::last_error() const {
    return impl_->error;
}

bool Config::polling() const noexcept {
    return impl_->poll.has_value();
}

} // namespace tessera::appfw
