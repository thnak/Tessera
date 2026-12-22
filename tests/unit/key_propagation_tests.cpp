// SPDX-License-Identifier: MIT
//
// Key events follow the browser's model (jsx-intrinsics-v1 common-and-events section 4): generated
// bindings on ancestors run in the capture and bubble phases, `stopPropagation` ends the walk, and
// the default actions (a text field's editing command, the character it types, Escape on an
// overlay, Tab) run after every handler unless one called `preventDefault`.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/event_payloads.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "key_propagation: " << message << "\n";
        ++failures;
    }
}

struct Log {
    std::string order;
    ui::text::EditController* editor = nullptr;
    std::string seen_text; // the field's text when a handler ran
};

struct Handler {
    Log* log = nullptr;
    char name = '?';
    bool stop = false;
    bool prevent = false;
    bool at_target = false;

    static void run(void* context, const ui::Event& event) {
        auto& self = *static_cast<Handler*>(context);
        self.log->order += self.name;
        self.at_target = ui::key_event_info(event).at_target;
        if (self.log->editor != nullptr) {
            self.log->seen_text = self.log->editor->buffer().text();
        }
        if (self.stop) {
            event.stop_propagation();
        }
        if (self.prevent) {
            event.prevent_default = true;
        }
    }
};

// root -> panel -> field (a text field); root -> next (focusable).
struct Scene {
    Log log;
    Handler root_capture{&log, 'R'};
    Handler panel_capture{&log, 'P'};
    Handler target{&log, 't'};
    Handler panel{&log, 'p'};
    Handler root_bubble{&log, 'r'};
    Handler key_up{&log, 'u'};
    ui::text::EditController editor;
    ui::text::TextInputRuntime runtime{editor};
    ui::Node root{1};
    ui::Node* field = nullptr;
    ui::Node* next = nullptr;
    ui::InputRouter router;

    Scene() {
        root.set_bounds({0, 0, 200, 200});
        ui::Node& box = root.add_child(std::make_unique<ui::Node>(2));
        field = &box.add_child(std::make_unique<ui::Node>(3));
        next = &root.add_child(std::make_unique<ui::Node>(4));
        field->set_focusable(true);
        next->set_focusable(true);
        editor.set_text("ab");
        log.editor = &editor;
        runtime.attach(field);
        // The field's editor is wired first, as generated code does.
        expect(ui::text::bind_text_input_events(*field, runtime), "the editor binds");
        root.bind_capture_event(ui::EventType::KeyDown, &Handler::run, &root_capture);
        box.bind_capture_event(ui::EventType::KeyDown, &Handler::run, &panel_capture);
        field->bind_event(ui::EventType::KeyDown, &Handler::run, &target);
        box.bind_event(ui::EventType::KeyDown, &Handler::run, &panel);
        box.bind_event(ui::EventType::KeyUp, &Handler::run, &key_up);
        root.bind_event(ui::EventType::KeyDown, &Handler::run, &root_bubble);
        router.focus_manager().set_root(root);
        expect(router.focus_manager().request_focus(field), "the field takes focus");
    }

    ui::InputDispatchResult send(ui::InputEventType type, ui::KeyCode key) {
        ui::InputEvent event;
        event.type = type;
        event.key = key;
        return router.dispatch(root, event);
    }
    ui::InputDispatchResult down(ui::KeyCode key) {
        return send(ui::InputEventType::KeyDown, key);
    }
    void type(char32_t character) {
        ui::InputEvent event;
        event.type = ui::InputEventType::Text;
        event.text_codepoint = static_cast<std::uint32_t>(character);
        router.dispatch(root, event);
    }
    [[nodiscard]] std::string text() const {
        return std::string(editor.buffer().text());
    }
};

void test_order_and_default() {
    Scene s;
    s.down(ui::key::kBackspace);
    expect(s.log.order == "RPtpr", "capture, target, bubble order: " + s.log.order);
    expect(s.log.seen_text == "ab", "the handlers run before the editing command");
    expect(s.text() == "a", "then the field edits");
    expect(s.target.at_target && !s.panel.at_target && !s.root_capture.at_target,
           "only the focused node's handler is at the target");
    s.send(ui::InputEventType::KeyUp, ui::key::kBackspace);
    expect(s.log.order == "RPtpru", "KeyUp bubbles too");
}

void test_stop_propagation_keeps_the_default() {
    Scene s;
    s.target.stop = true;
    s.down(ui::key::kBackspace);
    expect(s.log.order == "RPt", "a stopped key does not bubble");
    expect(s.text() == "a", "stopPropagation does not cancel the editing command");

    Scene c;
    c.root_capture.stop = true;
    c.down(ui::key::kBackspace);
    expect(c.log.order == "R", "a capture handler can claim the key");
    expect(c.text() == "a", "and the field still edits");
}

void test_prevent_default() {
    Scene s;
    s.panel.prevent = true;
    s.down(ui::key::kBackspace);
    expect(s.log.order == "RPtpr", "preventDefault does not stop the bubble");
    expect(s.text() == "ab", "an ancestor's preventDefault cancels the editing command");
    const ui::InputDispatchResult tab = s.down(ui::key::kTab);
    expect(tab.default_prevented && s.router.focus_manager().focused() == s.field,
           "and Tab does not move focus");

    // The character a prevented key would type is dropped; the next key types again.
    s.down('X');
    s.type(U'x');
    expect(s.text() == "ab", "a prevented key types nothing");
    s.panel.prevent = false;
    s.down('Y');
    s.type(U'y');
    expect(s.text() == "aby", "an unprevented key types");
    s.panel.prevent = true;
    s.down('Z');
    s.send(ui::InputEventType::KeyUp, 'Z');
    s.type(U'z');
    expect(s.text() == "abyz", "text with no prevented key down (an IME) is not dropped");
}

void test_escape_default() {
    Scene s;
    int closed = 0;
    s.router.set_escape_default(
        [](void* user) {
            ++*static_cast<int*>(user);
            return true;
        },
        &closed);
    s.down(ui::key::kEscape);
    expect(closed == 1 && s.log.order == "RPtpr", "Escape reaches the handlers, then the host");
    s.panel.prevent = true;
    s.down(ui::key::kEscape);
    expect(closed == 1, "preventDefault keeps the overlay open");
    s.router.focus_manager().clear_focus();
    s.down(ui::key::kEscape);
    expect(closed == 2, "Escape needs no focused node");
}

} // namespace

int main() {
    test_order_and_default();
    test_stop_propagation_keeps_the_default();
    test_prevent_default();
    test_escape_default();
    if (failures == 0) {
        tessera::testing::out() << "key propagation tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}
