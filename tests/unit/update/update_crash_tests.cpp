// SPDX-License-Identifier: MIT
//
// Kills the process at every mutating file-system call of a download, an apply, a health
// confirmation and a rollback, then starts again. Every start must run one complete version, and
// the update must still finish.

#include "update_test_support.hpp"

#include <string>

using namespace update_test;

namespace {

// The launched slot holds exactly the version the launch reports.
void check_complete(World& world, const LaunchInfo& info) {
    CHECK(info.version == "1.0.0" || info.version == "1.1.0");
    CHECK(!info.executable.empty());
    CHECK(world.fs.files[info.executable] == "binary " + info.version);
    CHECK(world.fs.files[info.slot_dir + "/payload.json"] == payload_json(info.version));
    if (info.version == "1.1.0") {
        CHECK(world.fs.files[info.slot_dir + "/assets/logo.txt"] == "logo of 1.1.0");
    }
}

// Returns false once `at` is past the last mutating call of `step`.
template<typename Prepare, typename Step, typename Verify>
bool crash_once(int at, Prepare prepare, Step step, Verify verify) {
    World world;
    CHECK(world.publish("1.1.0").has_value());
    prepare(world);
    world.fs.mutations = 0;
    world.fs.crash_at = at;
    step(world);
    const bool crashed = world.fs.dead;
    world.fs.revive();
    world.host.held.clear(); // the OS releases a dead process's locks
    verify(world);
    return crashed;
}

template<typename Prepare, typename Step, typename Verify>
void crash_everywhere(const char* name, Prepare prepare, Step step, Verify verify) {
    int at = 1;
    const int before = g_failures;
    while (crash_once(at, prepare, step, verify)) {
        ++at;
        if (g_failures != before) {
            tessera::testing::err() << name << ": first failure at call " << at - 1 << "\n";
            return;
        }
        CHECK(at < 500);
    }
    CHECK(at > 2); // the step really mutates
}

void finishes_update(World& world) {
    LaunchInfo info = world.boot();
    check_complete(world, info);
    if (info.version != "1.1.0") {
        CHECK(world.fetch().has_value());
        info = world.boot();
        check_complete(world, info);
    }
    CHECK(info.version == "1.1.0");
    CHECK(confirm_healthy(world.install(), world.fs, world.host, "1.1.0").has_value());
    check_complete(world, world.boot());
}

} // namespace

int main() {
    const auto nothing = [](World&) {};
    const auto stage = [](World& world) { [[maybe_unused]] const auto result = world.fetch(); };
    const auto boot = [](World& world) {
        [[maybe_unused]] const auto info = launch_boot(world.install(), world.fs, world.host);
    };
    const auto confirm = [](World& world) {
        [[maybe_unused]] const auto done =
            confirm_healthy(world.install(), world.fs, world.host, "1.1.0");
    };

    crash_everywhere("download", nothing, stage, finishes_update);
    crash_everywhere("apply", stage, boot, finishes_update);
    crash_everywhere(
        "confirm",
        [&](World& world) {
            stage(world);
            boot(world);
        },
        confirm,
        [](World& world) {
            // Unconfirmed is still under test; confirming again settles it.
            check_complete(world, world.boot());
            CHECK(confirm_healthy(world.install(), world.fs, world.host, "1.1.0").has_value());
            CHECK(world.boot().version == "1.1.0");
        });
    crash_everywhere(
        "rollback",
        [&](World& world) {
            stage(world);
            boot(world);
            boot(world);
        },
        boot,
        [](World& world) {
            const LaunchInfo info = world.boot();
            check_complete(world, info);
            CHECK(info.version == "1.0.0");
            CHECK(!world.state().pending);
        });
    // A second release over a healthy first one: the old slot is rewritten under crashes.
    crash_everywhere(
        "second download",
        [&](World& world) {
            stage(world);
            boot(world);
            confirm(world);
            CHECK(world.publish("1.2.0").has_value());
        },
        stage,
        [](World& world) {
            const LaunchInfo info = world.boot();
            CHECK(info.version == "1.1.0" || info.version == "1.2.0");
            CHECK(world.fs.files[info.executable] == "binary " + info.version);
        });
    return g_failures == 0 ? 0 : 1;
}
