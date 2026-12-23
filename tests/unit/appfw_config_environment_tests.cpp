// SPDX-License-Identifier: MIT
//
// The live environment layer (issue #1898): which persisted values replace the ones the process
// started with, expansion and PATH joining, and the delivery from a system event to a reload. The
// registry, the process environment, the executor and the clock are all driven by hand.

#include "tessera/appfw/config.hpp"
#include "tessera/appfw/system_event_bridge.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace tessera::appfw;
using tessera::hal::EnvironmentRegistry;
using tessera::hal::EnvironmentRegistryError;
using tessera::hal::EnvironmentRegistryValue;
using tessera::hal::EnvironmentScope;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "appfw_config_environment: " << message << "\n";
        ++g_failures;
    }
}

struct FakeRegistry final : EnvironmentRegistry {
    std::map<std::string, EnvironmentRegistryValue> machine;
    std::map<std::string, EnvironmentRegistryValue> user;
    bool broken = false;
    int queries = 0;

    std::expected<std::optional<EnvironmentRegistryValue>, EnvironmentRegistryError>
    query(EnvironmentScope scope, std::string_view name, std::size_t) override {
        ++queries;
        if (broken) {
            return std::unexpected(EnvironmentRegistryError::Unreadable);
        }
        const auto& values = scope == EnvironmentScope::Machine ? machine : user;
        const auto found = values.find(std::string(name));
        if (found == values.end()) {
            return std::nullopt;
        }
        return found->second;
    }
};

struct Process {
    std::map<std::string, std::string> values;

    ProcessEnvConfigSource::Reader reader() {
        return [this](const std::string& name) -> std::optional<std::string> {
            const auto found = values.find(name);
            return found == values.end() ? std::nullopt : std::optional(found->second);
        };
    }
};

std::string value_of(const ConfigValues& values, std::string_view key) {
    const auto found = values.find(key);
    return found == values.end() ? std::string("<unset>") : found->second;
}

ConfigValues load(ProcessEnvConfigSource& source, const ConfigKeys& keys) {
    auto result = source.load(keys);
    expect(result.has_value(), "the environment reads");
    return result.value_or(ConfigValues{});
}

void only_changed_values_replace_the_inherited_ones() {
    auto registry = std::make_shared<FakeRegistry>();
    registry->machine["HOST"] = {"machine"};
    registry->user["KEPT"] = {"persisted"};
    registry->user["GONE"] = {"persisted"};
    Process process;
    process.values = {{"HOST", "parent"}, {"KEPT", "parent"}, {"GONE", "parent"}, {"OWN", "own"}};
    ProcessEnvConfigSource source(process.reader(), registry);
    const ConfigKeys keys({"HOST", "KEPT", "GONE", "OWN", "NEW"});
    expect(source.follows_environment(), "a registry makes the source follow changes");

    ConfigValues values = load(source, keys);
    expect(value_of(values, "HOST") == "parent", "the start is the process block, not the registry");

    registry->machine["HOST"] = {"moved"};
    registry->user["NEW"] = {"added"};
    registry->user.erase("GONE");
    values = load(source, keys);
    expect(value_of(values, "HOST") == "moved", "a changed value applies");
    expect(value_of(values, "NEW") == "added", "a new value applies");
    expect(value_of(values, "GONE") == "<unset>", "a deleted value is gone");
    expect(value_of(values, "KEPT") == "parent", "an unchanged value keeps the parent's");
    expect(value_of(values, "OWN") == "own", "a variable the registry never had stays");

    registry->user["HOST"] = {"mine"};
    expect(value_of(load(source, keys), "HOST") == "mine", "the user's value wins");
    registry->user.erase("HOST");
    registry->machine["HOST"] = {"machine"};
    expect(value_of(load(source, keys), "HOST") == "parent", "back to the start, the parent's");
}

void references_expand_and_path_is_joined() {
    auto registry = std::make_shared<FakeRegistry>();
    registry->machine["Path"] = {R"(%SystemRoot%\system32;)", true};
    Process process;
    process.values = {{"SystemRoot", R"(C:\Windows)"}, {"Path", "inherited"}};
    ProcessEnvConfigSource source(process.reader(), registry);
    const ConfigKeys keys({"Path", "HOME_BIN", "LITERAL"});
    static_cast<void>(load(source, keys));

    registry->user["TOOLS"] = {R"(D:\tools)"};
    registry->user["Path"] = {R"(%TOOLS%\bin;%NOPE%;50%)", true};
    registry->user["HOME_BIN"] = {R"(%TOOLS%\bin)", true};
    registry->user["LITERAL"] = {"%TOOLS%"}; // REG_SZ is taken as written
    const ConfigValues values = load(source, keys);
    expect(value_of(values, "Path") == R"(C:\Windows\system32;D:\tools\bin;%NOPE%;50%)",
           "PATH is the machine's then the user's, expanded");
    expect(value_of(values, "HOME_BIN") == R"(D:\tools\bin)", "REG_EXPAND_SZ expands");
    expect(value_of(values, "LITERAL") == "%TOOLS%", "REG_SZ does not");

    registry->user["LOOP"] = {"%LOOP%", true};
    registry->user["HOME_BIN"] = {"%LOOP%", true};
    expect(load(source, keys).contains("HOME_BIN"), "a reference cycle ends");
}

void a_failed_read_is_an_error_after_the_start_only() {
    auto registry = std::make_shared<FakeRegistry>();
    registry->broken = true;
    Process process;
    process.values = {{"HOST", "parent"}};
    ProcessEnvConfigSource source(process.reader(), registry);
    const ConfigKeys keys({"HOST"});
    expect(value_of(load(source, keys), "HOST") == "parent", "the start needs no registry");
    registry->broken = false;
    registry->user["HOST"] = {"first"};
    expect(value_of(load(source, keys), "HOST") == "parent", "the first good read is the baseline");
    registry->broken = true;
    const auto failed = source.load(keys);
    expect(!failed && failed.error().code == ConfigErrorCode::Unreadable &&
               failed.error().key == "HOST",
           "a later failure is reported with the key only");
}

struct Harness {
    tessera::runtime::ManualClock clock;
    tessera::runtime::TimerQueue timers;
    tessera::runtime::CompletionQueue completions;
    tessera::runtime::ManualIoExecutor io;
    tessera::ui::UpdateScheduler scheduler;
    tessera::diagnostics::MemoryLogSink sink;
    tessera::diagnostics::Logger logger;
    SystemEventBridge bridge{scheduler};
    std::shared_ptr<FakeRegistry> registry = std::make_shared<FakeRegistry>();
    Process process;
    std::unique_ptr<Config> config;
    std::uint64_t sequence = 0;

    explicit Harness(bool with_bridge = true) {
        logger.add_sink(sink);
        std::vector<std::unique_ptr<ConfigSource>> sources;
        sources.push_back(std::make_unique<ProcessEnvConfigSource>(process.reader(), registry));
        const ConfigHost host{scheduler, completions, io,
                              timers,    clock,       nullptr,
                              &logger,   with_bridge ? &bridge : nullptr};
        config = std::make_unique<Config>(host, ConfigSchema{ConfigKeys({"TOKEN"}), {}, {}},
                                          std::move(sources));
        static_cast<void>(config->load());
    }

    // The fake dispatcher: what the platform's drained tick does with the OS broadcast.
    void broadcast() {
        tessera::hal::SystemEvent event;
        event.type = tessera::hal::OsEventType::EnvironmentChanged;
        event.sequence = ++sequence;
        static_cast<void>(bridge.publish({&event, 1}));
        scheduler.flush();
    }

    void settle() {
        clock.advance(0.25);
        timers.fire_due(clock.now_seconds());
        io.run(16);
        io.run_completions(16);
        scheduler.flush();
    }

    std::string token() const {
        const auto value = config->current()->get("TOKEN");
        return value ? std::string(*value) : std::string("<unset>");
    }
};

void a_system_event_reloads_off_the_ui_thread() {
    Harness h;
    h.registry->user["TOKEN"] = {"s3cr3t-VALUE"};
    const int before = h.registry->queries;
    h.broadcast();
    h.broadcast();
    expect(h.registry->queries == before, "the event reads nothing on the UI thread");
    h.settle();
    expect(h.token() == "s3cr3t-VALUE", "the new value is published after the debounce");
    h.registry->broken = true;
    h.broadcast();
    h.settle();
    expect(h.token() == "s3cr3t-VALUE", "a failed read keeps the last good values");
    for (const auto& record : h.sink.records()) {
        expect(record.message.find("s3cr3t") == std::string::npos, "no value is logged");
    }
}

void without_a_bridge_the_start_values_stay() {
    Harness h(false);
    h.registry->user["TOKEN"] = {"later"};
    h.broadcast();
    h.settle();
    expect(h.token() == "<unset>", "no dispatcher, no live update");
}

void teardown_during_and_after_dispatch_is_safe() {
    Harness h;
    // Subscribed after the Config, so it runs after it in the same pass.
    auto subscription = h.bridge.environment().subscribe(
        [](void* context, const TypedSystemEventBatch&) {
            static_cast<Harness*>(context)->config.reset();
        },
        &h);
    h.broadcast();
    expect(h.config == nullptr && h.timers.size() == 0, "destroyed inside the dispatch, no timer");
    h.broadcast();
    h.settle();
}

#ifdef _WIN32
void the_native_registry_reads_a_known_value() {
    const auto registry = tessera::hal::create_native_environment_registry();
    const auto os = registry->query(EnvironmentScope::Machine, "os", 1024);
    expect(os && *os && (*os)->text == "Windows_NT", "HKLM environment is readable, any case");
    const auto spec = registry->query(EnvironmentScope::Machine, "ComSpec", 1024);
    expect(spec && *spec && (*spec)->expand && (*spec)->text.starts_with('%'),
           "REG_EXPAND_SZ arrives unexpanded");
    const auto missing = registry->query(EnvironmentScope::User, "TESSERA_NO_SUCH_VARIABLE", 1024);
    expect(missing && !*missing, "a missing value is not an error");
}
#endif

} // namespace

int main() {
    only_changed_values_replace_the_inherited_ones();
    references_expand_and_path_is_joined();
    a_failed_read_is_an_error_after_the_start_only();
    a_system_event_reloads_off_the_ui_thread();
    without_a_bridge_the_start_values_stay();
    teardown_during_and_after_dispatch_is_safe();
#ifdef _WIN32
    the_native_registry_reads_a_known_value();
#endif
    return g_failures == 0 ? 0 : 1;
}
