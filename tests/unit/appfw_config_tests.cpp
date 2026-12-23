// SPDX-License-Identifier: MIT
//
// The layered app config (issue #1898): layering, the allowlist, the file and directory formats,
// debounce, dedup, the fail-safe reload, snapshot stability and the no-value diagnostics rule. No
// OS watch, thread, sleep or wall clock: the file system, the watcher, the executor and the clock
// are all driven by hand.

#include "tessera/appfw/config.hpp"
#include "tessera/appfw/filesystem_fake.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/hal/manual_file_watcher.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <atomic>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace tessera::appfw;
using tessera::hal::FileWatchSignal;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "appfw_config: " << message << "\n";
        ++g_failures;
    }
}

constexpr std::string_view kSecret = "s3cr3t-token-VALUE";
const std::string kFile = "/app/config/settings.json";
const std::string kDirectory = "/app/config.d";

ConfigSchema schema() {
    return ConfigSchema{ConfigKeys({"api.host", "api.token", "api.port", "flag"}),
                        {{"api.host", "default.example"}, {"api.port", "1"}, {"hidden", "x"}},
                        {{"api.port", "2"}}};
}

struct Harness {
    tessera::runtime::ManualClock clock;
    tessera::runtime::TimerQueue timers;
    tessera::runtime::CompletionQueue completions;
    tessera::runtime::ManualIoExecutor io;
    tessera::hal::ManualFileWatcher watcher;
    tessera::ui::UpdateScheduler scheduler;
    FakeFileSystem files;
    tessera::diagnostics::MemoryLogSink sink;
    tessera::diagnostics::Logger logger;
    MemoryConfigSource* memory = nullptr;
    std::unique_ptr<Config> config;
    std::string environment_host;
    int notifications = 0;
    Observable<std::uint64_t>::Subscription subscription;

    Harness() {
        logger.add_sink(sink);
    }

    ConfigHost host() {
        return ConfigHost{scheduler, completions, io, timers, clock, &watcher, &logger};
    }

    // Environment first on purpose: the layer, not the list order, decides precedence.
    std::unique_ptr<Config> make() {
        std::vector<std::unique_ptr<ConfigSource>> sources;
        sources.push_back(std::make_unique<ProcessEnvConfigSource>(
            [this](const std::string& name) -> std::optional<std::string> {
                if (name == "api.host" && !environment_host.empty()) {
                    return environment_host;
                }
                return std::nullopt;
            }));
        sources.push_back(std::make_unique<JsonFileConfigSource>(files, kFile));
        sources.push_back(std::make_unique<DirectoryConfigSource>(files, kDirectory));
        return std::make_unique<Config>(host(), schema(), std::move(sources));
    }

    void start() {
        config = make();
        static_cast<void>(config->load());
        subscription = config->changed().subscribe(
            [](void* context, const std::uint64_t&) {
                ++static_cast<Harness*>(context)->notifications;
            },
            this);
        scheduler.flush();
        notifications = 0;
    }

    void advance(double seconds) {
        clock.advance(seconds);
        timers.fire_due(clock.now_seconds());
    }

    // Runs everything that is ready: posted signals, then the read and its completion.
    void pump() {
        completions.run(16);
        io.run(16);
        io.run_completions(16);
        scheduler.flush();
    }

    void change(FileWatchSignal signal = FileWatchSignal::Changed) {
        watcher.emit("/app/config", signal);
        completions.run(16);
        advance(0.25);
        pump();
    }

    std::string get(std::string_view key) const {
        const auto value = config->current()->get(key);
        return value ? std::string(*value)
                     : std::string(config_error_name(ConfigErrorCode::Missing));
    }

    bool logged(std::string_view text) const {
        for (const auto& record : sink.records()) {
            if (record.message.find(text) != std::string::npos) {
                return true;
            }
        }
        return false;
    }
};

void layers_apply_in_the_documented_order() {
    Harness h;
    h.files.put(kFile, R"({"api": {"host": "file.example", "port": 3}, "flag": true})");
    h.files.put(kDirectory + "/10.json", R"({"api.host": "ten.example"})");
    h.files.put(kDirectory + "/20.json", R"({"api": {"host": "twenty.example"}})");
    h.files.put(kDirectory + "/api.token", std::string(kSecret) + "\n");
    h.files.put(kDirectory + "/.hidden.json", "not json");
    h.environment_host = "env.example";
    h.start();
    expect(h.get("api.host") == "env.example", "the environment is above every file");
    expect(h.get("api.port") == "3", "a file is above tessera.json and the defaults");
    expect(h.get("api.token") == kSecret, "a key file sets the key, newline removed");
    expect(h.config->current()->get_bool("flag").value_or(false), "a boolean reads as one");
    expect(h.config->current()->get_int("api.port").value_or(0) == 3, "an integer reads as one");
    expect(h.config->current()->get("hidden").error() == ConfigErrorCode::Undeclared,
           "an undeclared default is never readable");
    expect(h.config->set_override("api.host", "override.example").has_value(), "override");
    expect(h.get("api.host") == "override.example", "the override is on top");
    expect(h.config->set_override("hidden", "y").error() == ConfigErrorCode::Undeclared,
           "an undeclared override is refused");
    h.config->clear_override("api.host");
    expect(h.get("api.host") == "env.example", "clearing the override restores the layers");
}

void missing_files_leave_the_lower_layers() {
    Harness h;
    h.start();
    expect(h.get("api.host") == "default.example", "defaults apply");
    expect(h.get("api.port") == "2", "tessera.json is above the defaults");
    expect(!h.config->last_error(), "a missing file is not an error");
    expect(h.config->current()->get("flag").error() == ConfigErrorCode::Missing, "unset key");
}

void a_change_is_debounced_and_deduplicated() {
    Harness h;
    h.files.put(kFile, R"({"api.host": "one"})");
    h.start();
    const auto startup = h.config->startup();
    const auto request = h.config->current();
    h.files.put(kFile, R"({"api.host": "two"})");
    h.watcher.emit("/app/config", FileWatchSignal::Changed);
    h.completions.run(16);
    h.advance(0.2);
    h.watcher.emit("/app/config", FileWatchSignal::Changed);
    h.completions.run(16);
    h.advance(0.2);
    expect(h.io.pending_work() == 0, "a later signal restarts the debounce");
    h.advance(0.05);
    expect(h.io.pending_work() == 1, "one read for the burst");
    expect(h.get("api.host") == "one", "nothing changes before the read completes");
    h.pump();
    expect(h.get("api.host") == "two", "the new value is published");
    expect(h.notifications == 1, "one notification");
    expect(*request->get("api.host") == "one", "a taken snapshot never changes");
    expect(*startup->get("api.host") == "one", "the startup snapshot never changes");

    const auto generation = h.config->current()->generation();
    h.change();
    h.files.put(kFile, R"({"api.host": "two", "other": 1})");
    h.change();
    expect(h.config->current()->generation() == generation && h.notifications == 1,
           "a touch or an undeclared key publishes nothing");
}

void a_busy_directory_is_still_read() {
    Harness h;
    h.start();
    for (int i = 0; i < 20; ++i) {
        h.watcher.emit("/app/config", FileWatchSignal::Changed);
        h.completions.run(16);
        h.advance(0.2);
    }
    expect(h.io.pending_work() >= 1, "constant signals cannot postpone the read for ever");
}

void atomic_save_and_overflow_reread() {
    Harness h;
    h.files.put(kFile, R"({"api.host": "one"})");
    h.start();
    h.files.put(kFile + ".tmp", R"({"api.host": "renamed"})");
    expect(h.files.replace(kFile + ".tmp", kFile).has_value(), "rename");
    h.change();
    expect(h.get("api.host") == "renamed", "a save by rename is read");
    h.files.put(kDirectory + "/api.token", "t1");
    h.watcher.emit(kDirectory, FileWatchSignal::Overflow);
    h.completions.run(16);
    h.advance(0.25);
    h.pump();
    expect(h.get("api.token") == "t1", "an overflow lists the directory again");
}

void an_invalid_reload_keeps_the_last_good_snapshot() {
    Harness h;
    h.files.put(kFile, R"({"api.host": "good", "api.token": "t"})");
    h.start();
    const std::string broken = R"({"api.token": ")" + std::string(kSecret);
    h.files.put(kFile, broken);
    h.files.put(kDirectory + "/api.host", "from-directory");
    h.change();
    expect(h.get("api.host") == "good" && h.get("api.token") == "t",
           "nothing is applied, not even the healthy layer");
    expect(h.config->last_error() && h.config->last_error()->code == ConfigErrorCode::Malformed,
           "the error is named");
    h.change();
    expect(h.sink.records().size() == 1, "one diagnostic per distinct failure");
    expect(h.logged("settings.json") && h.logged("keeping the last good"), "diagnostic text");

    h.files.put(kFile, R"({"api.token": [")" + std::string(kSecret) + R"("]})");
    h.change();
    expect(h.config->last_error() && h.config->last_error()->code == ConfigErrorCode::BadValue &&
               h.config->last_error()->key == "api.token",
           "an array under a declared key is refused by name");
    expect(!h.logged(kSecret), "no value or file content reaches the log");

    h.files.put(kFile, R"({"api.host": "fixed"})");
    h.change();
    expect(h.get("api.host") == "from-directory" && !h.config->last_error(), "recovery");
}

void a_broken_file_at_startup_is_ignored_and_reported() {
    Harness h;
    h.files.put(kFile, "[]");
    h.config = h.make();
    const auto result = h.config->load();
    expect(!result && result.error().code == ConfigErrorCode::Malformed, "load reports it");
    expect(h.get("api.host") == "default.example", "the other layers still apply");
}

void an_unwatchable_directory_is_polled() {
    Harness h;
    h.watcher.set_supported(false);
    h.files.put(kFile, R"({"api.host": "one"})");
    h.start();
    expect(h.config->polling() && h.watcher.watch_count() == 0, "polling instead of watching");
    h.files.put(kFile, R"({"api.host": "polled"})");
    h.advance(2.0);
    h.pump();
    expect(h.get("api.host") == "polled", "the poll reads the change");
}

void a_lost_watch_falls_back_to_polling() {
    Harness h;
    h.start();
    expect(!h.config->polling(), "watched");
    h.change(FileWatchSignal::Lost);
    expect(h.config->polling(), "polled after the watch is gone");
}

void a_slow_older_read_cannot_overwrite_a_newer_one() {
    Harness h;
    h.files.put(kFile, R"({"api.host": "one"})");
    h.start();
    h.change();
    h.files.put(kFile, R"({"api.host": "two"})");
    h.config->request_reload();
    h.advance(0.25);
    h.io.run(16);
    h.files.put(kFile, R"({"api.host": "three"})");
    h.config->request_reload();
    h.advance(0.25);
    h.io.run(16);
    h.io.run_completions(16);
    expect(h.get("api.host") == "three", "the newest read wins");
}

void destroying_the_config_leaves_nothing_behind() {
    Harness h;
    h.start();
    h.watcher.emit("/app/config", FileWatchSignal::Changed);
    h.config->request_reload();
    h.advance(0.25);
    h.watcher.emit("/app/config", FileWatchSignal::Changed);
    h.subscription.unsubscribe();
    h.config.reset();
    expect(h.watcher.watch_count() == 0 && h.timers.size() == 0, "watches and timers are removed");
    h.pump();
}

void concurrent_readers_never_see_a_torn_snapshot() {
    Harness h;
    h.start();
    std::atomic<bool> stop{false};
    std::atomic<int> torn{0};
    std::thread reader([&] {
        while (!stop.load()) {
            const auto snapshot = h.config->current();
            const auto token = snapshot->get("api.token");
            const auto host = snapshot->get("api.host");
            if (token && host && *token != *host) {
                torn.fetch_add(1);
            }
        }
    });
    for (int i = 0; i < 200; ++i) {
        const std::string v = std::to_string(i);
        h.files.put(kFile, R"({"api.host": ")" + v + R"(", "api.token": ")" + v + R"("})");
        h.config->request_reload();
        h.advance(0.25);
        h.pump();
    }
    stop.store(true);
    reader.join();
    expect(torn.load() == 0, "a host and a token always come from one reload");
}

} // namespace

int main() {
    layers_apply_in_the_documented_order();
    missing_files_leave_the_lower_layers();
    a_change_is_debounced_and_deduplicated();
    a_busy_directory_is_still_read();
    atomic_save_and_overflow_reread();
    an_invalid_reload_keeps_the_last_good_snapshot();
    a_broken_file_at_startup_is_ignored_and_reported();
    an_unwatchable_directory_is_polled();
    a_lost_watch_falls_back_to_polling();
    a_slow_older_read_cannot_overwrite_a_newer_one();
    destroying_the_config_leaves_nothing_behind();
    concurrent_readers_never_see_a_torn_snapshot();
    return g_failures == 0 ? 0 : 1;
}
