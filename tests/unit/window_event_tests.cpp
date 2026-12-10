// SPDX-License-Identifier: MIT
//
// `window_event` (ADR-110, issue #1527): answers the dispatch of the one window event it listens
// to.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/behavior/window_event.hpp"

#include <array>
#include <string>

namespace {

using tessera::ui::behavior::ArgsView;
using tessera::ui::behavior::ArgValue;
using tessera::ui::behavior::Services;
using tessera::ui::behavior::Targets;
using tessera::ui::behavior::window_event_binding;
using tessera::ui::behavior::WindowEvent;
using tessera::ui::behavior::WindowEventKind;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "window_event: " << message << "\n";
        ++failures;
    }
}

std::array<ArgValue, 2> args(std::string_view name, std::uint32_t handler) {
    ArgValue event_name;
    event_name.kind = ArgValue::Kind::String;
    event_name.text = name;
    ArgValue callback;
    callback.kind = ArgValue::Kind::Handler;
    callback.handler = handler;
    return {event_name, callback};
}

void test_answers_only_its_event() {
    WindowEvent behavior;
    auto values = args("resize", 7);
    behavior.attach(Targets{}, Services{}, ArgsView{values});
    expect(behavior.handler_for_binding(window_event_binding(WindowEventKind::Resize)) == 7,
           "the resize binding resolves to the handler");
    expect(behavior.handler_for_binding(window_event_binding(WindowEventKind::Focus)) == 0,
           "another event does not");
    expect(behavior.handler_for_binding(1) == 0, "an ordinary router binding id does not");
    expect(behavior.outputs().empty(), "no outputs");
}

void test_update_retargets_and_detach_stops() {
    WindowEvent behavior;
    auto first = args("focus", 3);
    behavior.attach(Targets{}, Services{}, ArgsView{first});
    auto second = args("blur", 4);
    behavior.update(ArgsView{second});
    expect(behavior.handler_for_binding(window_event_binding(WindowEventKind::Focus)) == 0,
           "the old event stops");
    expect(behavior.handler_for_binding(window_event_binding(WindowEventKind::Blur)) == 4,
           "the new event answers");
    behavior.detach();
    expect(behavior.handler_for_binding(window_event_binding(WindowEventKind::Blur)) == 0,
           "a detached behavior answers nothing");
}

void test_unknown_name_listens_to_nothing() {
    WindowEvent behavior;
    auto values = args("online", 9);
    behavior.attach(Targets{}, Services{}, ArgsView{values});
    for (const auto kind :
         {WindowEventKind::Resize, WindowEventKind::Focus, WindowEventKind::Blur}) {
        expect(behavior.handler_for_binding(window_event_binding(kind)) == 0,
               "a name the host cannot deliver is inert");
    }
    WindowEventKind parsed = WindowEventKind::Resize;
    expect(WindowEvent::parse_name("blur", parsed) && parsed == WindowEventKind::Blur,
           "parse blur");
    expect(!WindowEvent::parse_name("Resize", parsed), "names are case sensitive");
}

} // namespace

int main() {
    test_answers_only_its_event();
    test_update_retargets_and_detach_stops();
    test_unknown_name_listens_to_nothing();
    return failures == 0 ? 0 : 1;
}
