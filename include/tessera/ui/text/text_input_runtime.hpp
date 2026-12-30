// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/hal/text_input.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/text/edit_controller.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::ui::text {

// Runtime half of the controlled-text-input contract (docs/specs/text-editing-v1.md section 12):
// wires one `EditController` to the scene node that owns it and turns every committed edit into
// exactly one `EventType::TextChange` scene event.
//
// Wiring (the owner is the app component or custom element that owns the field):
//
//     editor.attach(node);                       // node must outlive the runtime
//     // in the node's on_event, before/after any other handling:
//     if (runtime.handle_event(event)) { event.handled = true; }
//
// The change event is dispatched synchronously through the normal capture -> target -> bubble path
// with `dispatch_event_to`, so it reaches the node and its ancestors exactly like any other scene
// event. The controller consumes `Text`/`EditText`/`Composition*`/editing `KeyDown` events only
// while the attached node carries `PseudoState::Focus`; read-only controllers never mutate, so they
// never emit. `prevent_default`/already-`handled` source events are ignored by the controller and
// produce no change event.
//
// Emission rule: one change event per committed text mutation (Text insert, EditText/composition
// commit, Backspace/Delete/paste through the controller). Preedit `CompositionUpdate`s, selection
// or caret moves, the external controlled-value `set_text` sync, and auto-repeat events that do not
// mutate the text emit nothing. A repeated Backspace that really deletes is its own committed edit
// and emits once for that deletion.
//
// This class lives in `tessera_text_edit` rather than `tessera_scene` because the scene layer
// cannot depend on the text layer; it only uses the scene's public dispatch API.
class TextInputRuntime {
public:
    explicit TextInputRuntime(EditController& controller);

    TextInputRuntime(const TextInputRuntime&) = delete;
    TextInputRuntime& operator=(const TextInputRuntime&) = delete;

    // Attaches the scene node that receives the change events. `nullptr` detaches. No ownership:
    // the node must outlive the runtime (detach before destroying the node).
    void attach(Node* node);
    void detach() {
        attach(nullptr);
    }
    [[nodiscard]] Node* target() const {
        return target_;
    }

    // The controller this runtime drives. The owned field's focus/read-only/selection state, which
    // the app-layer caret seam reads (`EditController::caret_blink_active`), lives here; the owner
    // keeps it alive for the runtime's lifetime by construction.
    [[nodiscard]] EditController& controller() const {
        return *controller_;
    }

    // Runs one editing command by name through the controller (issue #1327): the default context
    // menu's items reach the same rules as the key chords, and a committed mutation emits its
    // `TextChange` and republishes the decoration exactly as `handle_event` does for a chord.
    // Returns what the controller returns (true when something changed). Not routed through a
    // scene event binding, for the same slot reason as `delete_surrounding`.
    bool run_command(EditCommand command, hal::Clipboard* clipboard = nullptr);
    [[nodiscard]] bool secure() const {
        return controller_->secure();
    }

    // Offers one scene event to the attached controller. Returns true when the controller consumed
    // it (the event is then marked `handled`). A committed mutation emits one `TextChange` event
    // before returning.
    bool handle_event(Event& event);
    // Const overload for node event bindings (which receive `const Event&`): works on a copy, so
    // the source event's `handled` flag stays advisory. Generated code that does not override
    // `Node::on_event` uses `bind_text_input_events` below instead of this call directly.
    bool handle_event(const Event& event);

    // Publishes the controller's caret/selection/preedit state into the attached node's
    // `PaintData::decoration` (Text-kind payload only). Generated controlled fields call this at
    // the end of `apply_state` because that rebuilds the PaintData, and the runtime calls it after
    // every handled event, so paint sees the caret without a timer. Caret visibility follows focus
    // (`EditController::caret_blink_active`) combined with the host-owned blink phase below.
    void publish_decoration();

    // The host-owned blink result (`CaretBlink::caret_visible`), pushed by the driver that owns the
    // clock. Paint has no timer, so the phase is a value the driver writes here and
    // `publish_decoration` copies into `TextDecoration::blink_phase`; the default (true) keeps the
    // pre-blink behaviour for a host that never wires a blink. Republishing is the caller's job:
    // this only records the value, so a driver that flips it calls `publish_decoration` too.
    void set_caret_blink_visible(bool visible) {
        caret_blink_visible_ = visible;
    }
    [[nodiscard]] bool caret_blink_visible() const {
        return caret_blink_visible_;
    }

    // Whether pressing Enter in this field submits. True for a single-line field whose owner bound
    // an `onSubmit` (issue #1246); a multiline field, or one with no submit handler, leaves Enter
    // to the editor (which inserts a newline only when multiline). When set, the runtime asks the
    // node to dispatch `EventType::TextSubmit` before the editor sees the key, and if a listener
    // consumed it the editor does not run (the web's `preventDefault` on submit).
    void set_submit_on_enter(bool submit) {
        submit_on_enter_ = submit;
    }
    [[nodiscard]] bool submit_on_enter() const {
        return submit_on_enter_;
    }

    // A form-scoped submit action (issue #1140 item 2): an owner that binds the field to a form
    // installs the form's submit path here, and a plain Enter in the single-line field runs it --
    // after the field's own `TextSubmit` handlers (and after its `TextChange` edit is folded in,
    // which is a no-op for Enter), consuming the key even when the field bound no `onSubmit` of
    // its own. Shift+Enter, auto-repeat and a multiline field never run it (Enter stays the line
    // break). The action is a plain function pointer plus context, never a scene binding, so it
    // costs no event-binding slot: the editor already takes six of a node's eight. `nullptr`
    // clears it. The owner keeps the context alive for the runtime's lifetime.
    using SubmitAction = void (*)(void* context);
    void set_submit_action(SubmitAction action, void* context) {
        submit_action_ = action;
        submit_action_context_ = context;
    }
    [[nodiscard]] bool has_submit_action() const {
        return submit_action_ != nullptr;
    }

    // The input method's "delete surrounding text" (issue #1130): `before` bytes before the caret
    // and `after` bytes after it, as one committed edit and so one `TextChange`. Gated on the
    // node's focus bit like `handle_event`; false when nothing was deleted. Not routed through a
    // scene event binding because the editor already takes six of a node's eight binding slots.
    bool delete_surrounding(std::size_t before, std::size_t after);

    // What the focused field holds, published to the platform's input method (keyboard layout,
    // prediction/learning off for a secret). Defaults to Normal; the owner sets it once. A secure
    // controller is always Password, so a `secure` flag that toggles (a reveal button) carries the
    // purpose with it and no owner can forget it.
    void set_purpose(hal::TextInputPurpose purpose) {
        purpose_ = purpose;
    }
    [[nodiscard]] hal::TextInputPurpose purpose() const {
        return controller_->secure() ? hal::TextInputPurpose::Password : purpose_;
    }

    // Between buffer offsets and offsets in the painted text, which a secure field masks
    // (secure_mask.hpp). Identity for any other field. A hit test or caret-geometry call works on
    // the painted text, so it converts with these.
    [[nodiscard]] std::size_t painted_offset(std::size_t buffer_offset) const;
    [[nodiscard]] std::size_t buffer_offset(std::size_t painted_offset) const;

    // The hint painted while the field is empty (issue #1101). Published into the decoration only
    // while the buffer is empty; republish (`publish_decoration`) after changing it.
    void set_placeholder(std::string_view placeholder) {
        placeholder_.assign(placeholder);
    }
    [[nodiscard]] const std::string& placeholder() const {
        return placeholder_;
    }

    // The single-line field's horizontal scroll, in logical pixels from the content box's start
    // edge (`TextDecoration::scroll_x`): paint shows the text window that keeps the caret in view
    // and the field's own `overflow: hidden` clips it, so typed text scrolls under the caret
    // instead of spilling past the border (docs/specs/text-editing-v1.md section 7,
    // `scrollPolicy: "caret"`). The runtime advances it after every event from the caret's painted
    // prefix and the node's content-box width, the same metrics paint uses; it only ever moves
    // when the caret would leave the window, and it clamps back when the text or the box shrinks.
    // A multiline field wraps instead and keeps it at zero.
    [[nodiscard]] float scroll_x() const {
        return scroll_x_;
    }
    void set_scroll_x(float scroll_x) {
        scroll_x_ = scroll_x < 0.0f ? 0.0f : scroll_x;
    }

    // Number of `TextChange` events emitted since construction (diagnostics/tests).
    [[nodiscard]] std::size_t change_events() const {
        return change_events_;
    }
    // `handled` flag of the most recently dispatched change event. The runtime marks it when the
    // target has a `TextChange` binding; an `on_event` handler may also set it.
    [[nodiscard]] bool last_change_handled() const {
        return last_change_handled_;
    }

private:
    void emit_change();
    // Dispatches `EventType::TextSubmit` to the attached node and bubbles it; returns true when a
    // listener consumed it (the caller then skips the editor, like `preventDefault` on submit).
    bool dispatch_submit(Event& key_event);
    // True when this key is a plain (unshifted, non-repeat) Enter in a single-line field: the
    // only Enter that submits, whether by the field's own `onSubmit` or by a form submit action.
    [[nodiscard]] bool is_submit_enter(const Event& event) const;

    EditController* controller_ = nullptr;
    Node* target_ = nullptr;
    std::uint64_t seen_committed_edits_ = 0;
    std::size_t change_events_ = 0;
    bool last_change_handled_ = false;
    // The host-owned blink phase, copied into every decoration this runtime publishes. True keeps
    // the paint default, so a host that never wires a blink paints a steady caret.
    bool caret_blink_visible_ = true;
    bool submit_on_enter_ = false;
    SubmitAction submit_action_ = nullptr;
    void* submit_action_context_ = nullptr;
    float scroll_x_ = 0.0f;
    hal::TextInputPurpose purpose_ = hal::TextInputPurpose::Normal;
    std::string placeholder_;
};

// Trampoline for a node event binding: forwards the bound scene event to the runtime. Declared
// outside the class so generated code can register it without a lambda.
inline void text_input_event_trampoline(void* context, const Event& event) {
    static_cast<TextInputRuntime*>(context)->handle_event(event);
}

// Binds the six source event types a text field consumes (`Text`, `EditText`, the composition
// family and `KeyDown`) to `runtime` on `node`. This is the wiring path for generated components,
// which build plain `Node` trees and register event bindings instead of overriding
// `Node::on_event`. The editing command of a key is the field's default action: it runs after every
// `onKeyDown` of the dispatch, unless one prevented the default. The wiring consumes six of the
// node's eight binding slots; bind the `TextChange` handler separately (one more slot, seven
// total). Returns false when a binding is rejected (null node/handler or the slot budget is
// exhausted).
template<typename NodeT> bool bind_text_input_events(NodeT& node, TextInputRuntime& runtime) {
    constexpr EventType kTypes[] = {EventType::Text, EventType::EditText,
                                    EventType::CompositionStart, EventType::CompositionUpdate,
                                    EventType::CompositionEnd};
    for (const EventType type : kTypes) {
        if (!node.bind_event(type, &text_input_event_trampoline, &runtime)) {
            return false;
        }
    }
    return node.bind_default_action(EventType::KeyDown, &text_input_event_trampoline, &runtime);
}

} // namespace tessera::ui::text
