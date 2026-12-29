// SPDX-License-Identifier: MIT

// The pure halves of the app runtime (issue #1238): the frame-hook list and the mount helper.

#include "tessera/app/frame_hooks.hpp"
#include "tessera/app/mounted_app.hpp"
#include "tessera/testing/expect.hpp"

#include <string>

namespace {

using tessera::app::FrameHooks;

void check(bool condition, const char* message) {
    (void)tessera::testing::expect(condition, message);
}

struct Log {
    std::string text;
    FrameHooks* hooks = nullptr;
    FrameHooks::Id self = 0;
};

void write_a(void* user) {
    static_cast<Log*>(user)->text += 'a';
}
void write_b(void* user) {
    static_cast<Log*>(user)->text += 'b';
}
void once_then_add(void* user) {
    auto& log = *static_cast<Log*>(user);
    log.text += 'o';
    log.hooks->remove(log.self);
    log.hooks->add(&write_b, &log);
}

void test_hooks() {
    FrameHooks hooks;
    Log log;
    const auto a = hooks.add(&write_a, &log);
    hooks.add(&write_b, &log);
    check(hooks.add(nullptr, &log) == 0, "a null hook is refused");
    hooks.run();
    check(log.text == "ab", "hooks run in the order added");
    hooks.remove(a);
    hooks.run();
    check(log.text == "abb" && hooks.size() == 1, "a removed hook is not called");

    FrameHooks changing;
    Log edits;
    edits.hooks = &changing;
    edits.self = changing.add(&once_then_add, &edits);
    changing.run();
    check(edits.text == "o", "a hook added during a run waits for the next one");
    changing.run();
    check(edits.text == "ob", "a hook that removed itself is not called again");
}

struct FakeApp {
    std::string* log;
    void build(int&) {
        *log += "build ";
    }
    void attach_scheduler(int&) {
        *log += "attach ";
    }
    void mount(const int& services) {
        *log += "mount:" + std::to_string(services) + " ";
    }
    void update() {
        *log += "update ";
    }
    void unmount() {
        *log += "unmount ";
    }
};

struct StaticApp {
    int* built;
    void build(int&) {
        ++*built;
    }
};

void test_mounted_app() {
    std::string log;
    int root = 0;
    int scheduler = 0;
    const int services = 7;
    FakeApp app{&log};
    {
        tessera::app::MountedApp<FakeApp> mounted(app, root, scheduler, services);
        check(log == "build attach mount:7 update ", "mounts in the valid order");
        mounted.unmount();
    }
    check(log == "build attach mount:7 update unmount ", "unmounts once");

    int built = 0;
    StaticApp plain{&built};
    {
        const tessera::app::MountedApp<StaticApp> mounted(plain, root, scheduler);
    }
    check(built == 1, "a component with only build() mounts");
}

} // namespace

int main() {
    test_hooks();
    test_mounted_app();
    return tessera::testing::failures();
}
