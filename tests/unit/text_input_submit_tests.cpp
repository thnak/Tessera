// SPDX-License-Identifier: MIT
//
// `TextInputRuntime` submit-on-Enter (issue #1246). A single-line field whose owner bound
// `onSubmit` dispatches the scene's `TextSubmit` event before the editor sees the key, and a bound
// submit handler on the field consumes the key (the web's `preventDefault` on submit). The
// payload carries the field value, the event bubbles, Shift+Enter is never a submit, a multiline
// field keeps Enter for the line break, and a field with no submit handler leaves the key to the
// editor.

#include "tessera/testing/err_stream.hpp"
#include "text_input_runtime_fixture.hpp"

namespace {

using namespace tessera::test::text_input;
using ui::EventType;
using ui::Modifier;
namespace key = ui::key;

struct SubmitSink {
    std::string value;
    int calls = 0;
};

void on_submit(void* context, const ui::TextSubmitEvent& event) {
    auto* out = static_cast<SubmitSink*>(context);
    out->value.assign(event.value.data(), event.value.size());
    ++out->calls;
}

bool submit_dispatch_and_consume() {
    Fixture fixture;
    fixture.controller.set_text("hello");
    fixture.runtime.set_submit_on_enter(true);
    SubmitSink sink;
    ui::TextSubmitBinding submit_binding{&on_submit, &sink};
    if (!expect(ui::bind_text_submit(*fixture.input, submit_binding),
                "the field binds a TextSubmit handler")) {
        return false;
    }
    ui::Event enter = key_event(key::kEnter);
    return expect(fixture.runtime.handle_event(enter), "a consumed submit consumes the key") &&
           expect(sink.calls == 1, "the submit handler ran once") &&
           expect(sink.value == "hello", "the submit payload carries the field value") &&
           expect(fixture.controller.buffer().text() == "hello",
                  "a consumed submit does not insert a newline") &&
           expect(fixture.count_log(EventType::TextSubmit) >= 1, "TextSubmit bubbled to the root");
}

bool shift_enter_is_not_submit() {
    Fixture fixture;
    fixture.controller.set_text("x");
    fixture.runtime.set_submit_on_enter(true);
    SubmitSink sink;
    ui::TextSubmitBinding submit_binding{&on_submit, &sink};
    if (!expect(ui::bind_text_submit(*fixture.input, submit_binding), "submit bound")) {
        return false;
    }
    ui::Event shift_enter = key_event(key::kEnter, Modifier::Shift);
    fixture.runtime.handle_event(shift_enter);
    return expect(sink.calls == 0, "Shift+Enter does not submit");
}

bool unbound_submit_leaves_the_key() {
    // No TextSubmit listener: the runtime does not consume Enter, and a single-line field inserts
    // nothing anyway.
    Fixture fixture;
    fixture.runtime.set_submit_on_enter(true);
    ui::Event enter = key_event(key::kEnter);
    return expect(!fixture.runtime.handle_event(enter),
                  "an unhandled submit leaves the key to the editor") &&
           expect(fixture.controller.buffer().text().empty(),
                  "a single-line field inserts nothing");
}

bool multiline_keeps_enter() {
    Fixture fixture;
    fixture.controller.set_multiline(true);
    fixture.runtime.set_submit_on_enter(true);
    ui::Event enter = key_event(key::kEnter);
    return expect(fixture.runtime.handle_event(enter), "multiline Enter is handled") &&
           expect(fixture.controller.buffer().text() == "\n", "multiline Enter inserts a newline");
}

bool flag_off_never_submits() {
    // Default: `set_submit_on_enter` is false, so a bound submit handler does not fire on Enter.
    Fixture fixture;
    fixture.controller.set_text("y");
    SubmitSink sink;
    ui::TextSubmitBinding submit_binding{&on_submit, &sink};
    if (!expect(ui::bind_text_submit(*fixture.input, submit_binding), "submit bound")) {
        return false;
    }
    ui::Event enter = key_event(key::kEnter);
    fixture.runtime.handle_event(enter);
    return expect(sink.calls == 0, "a field without submit-on-enter never submits");
}

} // namespace

int main() {
    bool ok = submit_dispatch_and_consume();
    ok = shift_enter_is_not_submit() && ok;
    ok = unbound_submit_leaves_the_key() && ok;
    ok = multiline_keeps_enter() && ok;
    ok = flag_off_never_submits() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "text_input_submit: ok\n";
    return 0;
}
