// SPDX-License-Identifier: MIT

// The owner seam of the behavior route (issue #1183): `InputPump` reports the accelerator bindings
// that fired during a pump(), runs the post-dispatch hook once per batch that consumed events, and
// reports PointerDown/PointerUp positions to the view-transition pointer-origin observer (issue
// #1810).

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <span>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

struct Log {
    int hook_calls = 0;
    int accelerator_calls = 0;
    std::vector<ui::BindingId> fired;
    ui::InputRouter* router_seen = nullptr;
    // What the hook saw of the pump itself while it ran.
    std::size_t pump_fired_inside = 0;
};

void on_accelerator(void* user, const ui::InputEvent&) {
    ++static_cast<Log*>(user)->accelerator_calls;
}

ui::InputEvent key_down(std::uint32_t key, ui::Modifier modifiers) {
    ui::InputEvent event;
    event.type = ui::InputEventType::KeyDown;
    event.key = key;
    event.modifiers = modifiers;
    return event;
}

ui::InputEvent pointer(ui::InputEventType type, float x, float y) {
    ui::InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.pointer_id = 1;
    return event;
}

struct PointerLog {
    int calls = 0;
    float last_x = 0.0f;
    float last_y = 0.0f;
};

void on_pointer(void* user, const ui::InputEvent& event) {
    auto& log = *static_cast<PointerLog*>(user);
    ++log.calls;
    log.last_x = event.x;
    log.last_y = event.y;
}

} // namespace

int main() {
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    ui::Node root(1);
    root.set_bounds({0, 0, 100, 100});
    ui::InputPump pump;
    Log log;

    ui::KeyChord chord;
    chord.key = 'S';
    chord.modifiers = ui::Modifier::Control;
    const ui::BindingId id = pump.router().accelerators().add(chord, &on_accelerator, &log);
    check(id != ui::kInvalidBindingId, "the accelerator registers");

    struct Hooked {
        Log* log;
        ui::InputPump* pump;
    } hooked{&log, &pump};
    pump.set_post_dispatch(
        [](void* user, ui::InputRouter& router, std::span<const ui::BindingId> fired) {
            auto& self = *static_cast<Hooked*>(user);
            ++self.log->hook_calls;
            self.log->router_seen = &router;
            self.log->fired.assign(fired.begin(), fired.end());
            self.log->pump_fired_inside = self.pump->fired_accelerators().size();
        },
        &hooked);

    // A batch with no events consumes nothing: the hook does not run.
    (void)pump.pump(root, loop);
    check(log.hook_calls == 0, "an empty pump does not run the hook");
    check(pump.fired_accelerators().empty(), "nothing fired");

    // Ctrl+S fires the binding; the hook sees the router and the id, once, after the batch.
    check(pump.queue().push(key_down('S', ui::Modifier::Control)), "the key queues");
    (void)pump.pump(root, loop);
    check(log.accelerator_calls == 1, "the accelerator callback ran");
    check(log.hook_calls == 1, "the hook ran once");
    check(log.router_seen == &pump.router(), "the hook receives the pump's router");
    check(log.fired.size() == 1 && log.fired[0] == id, "the hook receives the fired binding id");
    check(log.pump_fired_inside == 1, "fired_accelerators() is readable inside the hook");
    check(pump.fired_accelerators().size() == 1, "the pump keeps the batch's fired list");

    // Two fires in one batch arrive in dispatch order, in one hook call.
    check(pump.queue().push(key_down('S', ui::Modifier::Control)), "first key queues");
    check(pump.queue().push(key_down('S', ui::Modifier::Control)), "second key queues");
    (void)pump.pump(root, loop);
    check(log.hook_calls == 2 && log.fired.size() == 2, "two fires in one batch, one hook call");

    // A consumed event that fired nothing still runs the hook (outputs follow pointer/focus too),
    // with an empty fired list; the previous batch's list does not leak into it.
    check(pump.queue().push(key_down('X', ui::Modifier::None)), "a plain key queues");
    (void)pump.pump(root, loop);
    check(log.hook_calls == 3 && log.fired.empty(), "an unbound key runs the hook with no fires");

    // Overflow past the bound is counted, never written out of range.
    for (std::size_t i = 0; i < ui::InputPump::kMaxFiredPerPump + 3; ++i) {
        check(pump.queue().push(key_down('S', ui::Modifier::Control)), "burst key queues");
    }
    (void)pump.pump(root, loop);
    check(pump.fired_accelerators().size() == ui::InputPump::kMaxFiredPerPump,
          "the fired list is bounded");
    check(pump.dropped_accelerators() == 3, "the excess is counted");

    // Clearing the hook stops the calls.
    pump.set_post_dispatch(nullptr);
    const int before = log.hook_calls;
    check(pump.queue().push(key_down('S', ui::Modifier::Control)), "key queues");
    (void)pump.pump(root, loop);
    check(log.hook_calls == before, "a cleared hook is not called");

    // The view-transition pointer observer sees PointerDown and PointerUp (the position the
    // `origin: "pointer"` rule reads) and ignores moves and keys.
    PointerLog pointer_log;
    pump.set_pointer_observer(&on_pointer, &pointer_log);
    check(pump.queue().push(pointer(ui::InputEventType::PointerDown, 12.0f, 34.0f)),
          "pointer down queues");
    check(pump.queue().push(pointer(ui::InputEventType::PointerMove, 56.0f, 78.0f)),
          "pointer move queues");
    check(pump.queue().push(pointer(ui::InputEventType::PointerUp, 90.0f, 91.0f)),
          "pointer up queues");
    (void)pump.pump(root, loop);
    check(pointer_log.calls == 2, "only down and up reach the observer");
    check(pointer_log.last_x == 90.0f && pointer_log.last_y == 91.0f,
          "the observer carries the last pointer-up position");
    pump.set_pointer_observer(nullptr);
    check(pump.queue().push(pointer(ui::InputEventType::PointerDown, 1.0f, 2.0f)),
          "pointer down queues after clear");
    (void)pump.pump(root, loop);
    check(pointer_log.calls == 2, "a cleared observer is not called");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "input_pump_behavior: ok\n";
    return 0;
}
