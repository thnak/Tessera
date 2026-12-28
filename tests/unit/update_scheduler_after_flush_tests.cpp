// SPDX-License-Identifier: MIT
//
// UpdateTicket::after_flush (#1091): the callback runs once, after the flush has no dirty ticket
// left, also when a later pass re-dirtied the asker; detaching drops it.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <string>

namespace {

using tessera::ui::UpdateScheduler;
using tessera::ui::UpdateTicket;

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "update_scheduler_after_flush: " << message << "\n";
        ++failures;
    }
}

// `field` is attached before `store`, so the store's update re-dirties it in a second pass: the
// order an observable created after its reader gives.
struct Scene {
    UpdateScheduler scheduler;
    UpdateTicket field;
    UpdateTicket store;
    std::string log;
    int wakes = 0;

    Scene() {
        field.context = this;
        field.update = [](void* context) { static_cast<Scene*>(context)->log += 'f'; };
        store.context = this;
        store.update = [](void* context) {
            auto* scene = static_cast<Scene*>(context);
            scene->log += 's';
            scene->field.schedule();
        };
        scheduler.set_wake([](void* context) { ++static_cast<Scene*>(context)->wakes; }, this);
        scheduler.attach(field);
        scheduler.attach(store);
    }

    static void settle(void* context) {
        static_cast<Scene*>(context)->log += '!';
    }
};

void runs_once_after_every_pass() {
    Scene scene;
    scene.field.schedule();
    scene.store.schedule();
    scene.field.after_flush(&Scene::settle);
    scene.field.after_flush(&Scene::settle);
    scene.scheduler.flush();
    expect(scene.log == "fsf!", "once, after the second pass");
    scene.scheduler.flush();
    expect(scene.log == "fsf!", "not again");
}

void alone_wakes_the_loop() {
    Scene scene;
    scene.field.after_flush(&Scene::settle);
    expect(scene.wakes == 1 && scene.scheduler.pending(), "a request alone asks for a flush");
    scene.scheduler.flush();
    expect(scene.log == "!" && !scene.scheduler.pending(), "and runs in it");
}

void detach_drops_it() {
    Scene scene;
    scene.field.after_flush(&Scene::settle);
    scene.scheduler.detach(scene.field);
    scene.scheduler.flush();
    expect(scene.log.empty(), "a detached ticket's request is dropped");
    scene.field.after_flush(&Scene::settle);
    scene.scheduler.flush();
    expect(scene.log.empty(), "asking while detached is a no-op");
}

void a_mark_from_the_callback_waits_for_the_next_flush() {
    Scene scene;
    scene.store.after_flush([](void* context) { static_cast<Scene*>(context)->field.schedule(); });
    scene.scheduler.flush();
    expect(scene.log.empty() && scene.scheduler.pending(), "not run in the same flush");
    scene.scheduler.flush();
    expect(scene.log == "f", "run by the next");
}

} // namespace

int main() {
    runs_once_after_every_pass();
    alone_wakes_the_loop();
    detach_drops_it();
    a_mark_from_the_callback_waits_for_the_next_flush();
    return failures == 0 ? 0 : 1;
}
