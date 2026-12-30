// SPDX-License-Identifier: MIT

#include "tessera/ui/input.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/text/secure_mask.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace tessera::ui::text {
namespace {

std::uint32_t clamp_offset(EditOffset offset) {
    return static_cast<std::uint32_t>(
        std::min<EditOffset>(offset, static_cast<EditOffset>(0xFFFFFFFFU)));
}

bool is_text_input_event(EventType type) {
    switch (type) {
    case EventType::Text:
    case EventType::EditText:
    case EventType::CompositionStart:
    case EventType::CompositionUpdate:
    case EventType::CompositionEnd:
    case EventType::KeyDown:
        return true;
    default:
        return false;
    }
}

} // namespace

TextInputRuntime::TextInputRuntime(EditController& controller)
    : controller_(&controller),
      seen_committed_edits_(controller.committed_edit_count()) {}

bool TextInputRuntime::handle_event(const Event& event) {
    Event copy = event;
    return handle_event(copy);
}

void TextInputRuntime::attach(Node* node) {
    // Keep the node's reverse pointer in step so the app-layer caret seam can find this runtime by
    // walking the tree (issue #1273); clear the old node's first, so a moved field is not claimed
    // by two nodes.
    if (target_ != nullptr && target_ != node && target_->text_runtime() == this) {
        target_->set_text_runtime(nullptr);
    }
    target_ = node;
    if (target_ != nullptr) {
        target_->set_text_runtime(this);
    }
    // Attaching must not replay edits that happened before the bind: start from the current count.
    seen_committed_edits_ = controller_->committed_edit_count();
}

bool TextInputRuntime::handle_event(Event& event) {
    if (target_ == nullptr) {
        return false;
    }
    // Focus/Blur are not part of the text-input event family, but an owner that binds them still
    // wants the caret to appear/disappear: publish and stay passive (never consume).
    if (event.type == EventType::Focus || event.type == EventType::Blur) {
        publish_decoration();
        return false;
    }
    if (!is_text_input_event(event.type)) {
        return false;
    }
    // Text/IME/key events only reach a focused field; the scene routes them to the focused node,
    // but the runtime is also usable directly, so gate on the node's focus bit as well.
    if (!style::has_state(target_->pseudo_state(), style::PseudoState::Focus)) {
        return false;
    }
    // Enter submits a single-line field. The field's own `onSubmit` (issue #1246) runs first,
    // BEFORE the editor so a listener can `preventDefault` the key (the web's `preventDefault`
    // on submit): `dispatch_event_to` bubbles through the field's ancestors, so a listener on an
    // enclosing form sees it and can stop the default. The event carries the field's value and
    // selection, which the node's text-change path already publishes into `text_view`. A
    // form submit action (issue #1140 item 2) runs after those handlers -- the documented order
    // is field handler, then form submit -- and consumes the key even when the field bound no
    // handler of its own, so Enter submits the form exactly like its submit button does.
    if (is_submit_enter(event)) {
        bool consumed = false;
        if (submit_on_enter_) {
            consumed = dispatch_submit(event);
        }
        if (submit_action_ != nullptr) {
            submit_action_(submit_action_context_);
            consumed = true;
        }
        if (consumed) {
            event.handled = true;
            publish_decoration();
            return true;
        }
    }
    const bool consumed = controller_->handle_event(event);
    if (consumed) {
        event.handled = true;
    }
    const std::uint64_t edits = controller_->committed_edit_count();
    if (edits != seen_committed_edits_) {
        seen_committed_edits_ = edits;
        emit_change();
    }
    // Caret/selection/preedit follows every event (typing, caret moves, IME updates) so paint never
    // shows a stale caret. A change handler may run apply_state (which rebuilds PaintData and calls
    // back into publish_decoration), so this runs after the change dispatch.
    publish_decoration();
    return consumed;
}

bool TextInputRuntime::run_command(EditCommand command, hal::Clipboard* clipboard) {
    const bool ran = controller_->run(command, clipboard);
    const std::uint64_t edits = controller_->committed_edit_count();
    if (edits != seen_committed_edits_) {
        seen_committed_edits_ = edits;
        emit_change();
    }
    publish_decoration();
    return ran;
}

bool TextInputRuntime::delete_surrounding(std::size_t before, std::size_t after) {
    if (target_ == nullptr ||
        !style::has_state(target_->pseudo_state(), style::PseudoState::Focus)) {
        return false;
    }
    const bool deleted = controller_->delete_surrounding(before, after);
    const std::uint64_t edits = controller_->committed_edit_count();
    if (edits != seen_committed_edits_) {
        seen_committed_edits_ = edits;
        emit_change();
    }
    publish_decoration();
    return deleted;
}

std::size_t TextInputRuntime::painted_offset(std::size_t buffer_offset) const {
    return controller_->secure() ? masked_offset(controller_->buffer().text(), buffer_offset)
                                 : buffer_offset;
}

std::size_t TextInputRuntime::buffer_offset(std::size_t painted_offset) const {
    return controller_->secure() ? unmasked_offset(controller_->buffer().text(), painted_offset)
                                 : painted_offset;
}

void TextInputRuntime::publish_decoration() {
    if (target_ == nullptr) {
        return;
    }
    std::optional<PaintData> data = target_->paint_data();
    if (!data.has_value() || data->kind != PaintKind::Text) {
        return;
    }
    const EditBuffer& buffer = controller_->buffer();
    const bool focused = style::has_state(target_->pseudo_state(), style::PseudoState::Focus);
    // What paint shows: the buffer, or one bullet per cluster for a secure field. Every offset
    // below is into this string.
    const bool secure = controller_->secure();
    if (secure) {
        target_->set_secret_text(true); // stays on when a reveal toggle turns `secure` off
    }
    const std::string masked = secure ? mask_secure_text(buffer.text()) : std::string();
    const std::string_view value = secure ? std::string_view(masked) : buffer.text();
    TextDecoration decoration;
    decoration.caret_byte_offset = painted_offset(static_cast<std::size_t>(buffer.caret()));
    decoration.selection_begin = painted_offset(static_cast<std::size_t>(buffer.selection_start()));
    decoration.selection_end = painted_offset(static_cast<std::size_t>(buffer.selection_end()));
    decoration.caret_visible = controller_->caret_blink_active(focused);
    // The host owns the blink clock, so the phase is whatever it last pushed. A host that never
    // wires a blink leaves this true, which keeps the pre-blink steady caret.
    decoration.blink_phase = caret_blink_visible_ ? 1.0f : 0.0f;
    const EditController::PreeditRange preedit = controller_->preedit_range();
    if (preedit.active) {
        decoration.composition_active = true;
        decoration.preedit_begin = painted_offset(static_cast<std::size_t>(preedit.begin));
        decoration.preedit_end = painted_offset(static_cast<std::size_t>(preedit.end));
        if (secure) {
            decoration.preedit_text = mask_secure_text(preedit.text);
        } else {
            decoration.preedit_text.assign(preedit.text);
        }
    }
    if (buffer.text().empty() && !preedit.active) {
        decoration.placeholder = placeholder_;
    }
    // The single-line window follows the caret (`scrollPolicy: "caret"`): the painted prefix up
    // to the caret decides how far the text has scrolled, measured with the same deterministic
    // stub paint uses when no font source is wired, so the runtime and the decoration paint agree
    // without the runtime owning a metrics source. A multiline field wraps onto new lines and
    // never scrolls sideways. The update runs before the dirty comparison below, so a scroll-only
    // change (a caret move past the edge, a resize) still republishes.
    if (!controller_->multiline()) {
        const TextStyle text_style;
        const paint::StubPaintTextMetrics metrics;
        const float caret_prefix = metrics.advance(
            value.substr(0, std::min<std::size_t>(decoration.caret_byte_offset, value.size())),
            text_style);
        const float line_width = metrics.advance(value, text_style);
        const float content_width = std::max(0.0f, target_->bounds().width);
        const float maximum = std::max(0.0f, line_width - content_width);
        float next = std::clamp(scroll_x_, 0.0f, maximum);
        if (caret_prefix < next) {
            next = caret_prefix;
        } else if (caret_prefix > next + content_width) {
            next = caret_prefix - content_width;
        }
        scroll_x_ = std::clamp(next, 0.0f, maximum);
    } else {
        scroll_x_ = 0.0f;
    }
    decoration.scroll_x = scroll_x_;
    // The painted text follows the buffer (masked when secure). A field whose node was built with
    // an empty payload (the Android shell's, and any generated field that starts empty) would
    // otherwise paint nothing while the buffer filled up: the caret would move over blank space.
    // The comparison is on the whole payload so an unchanged buffer still costs no dirty mark.
    const bool text_changed = data->text != value;
    if (!text_changed && data->decoration() == decoration) {
        return;
    }
    data->text.assign(value);
    data->decoration_mut() = std::move(decoration);
    target_->set_paint_data(std::move(*data));
}

void TextInputRuntime::emit_change() {
    const EditBuffer& buffer = controller_->buffer();
    const std::string_view value = buffer.text();

    Event change;
    change.type = EventType::TextChange;
    // The borrowed view points into the edit buffer: it is valid for the duration of this dispatch
    // only. A change handler must not mutate the same controller re-entrantly (that would
    // invalidate the view); copy the value if it must be stored.
    change.text_view = value.data();
    change.text_view_size = static_cast<std::uint32_t>(value.size());
    // The same payload through the general borrowed-text channel, so a sink that reads `text`
    // rather than `text_view` still sees it without the event owning a 256-byte copy.
    change.set_text(value);
    // Half-open UTF-8 byte offsets (the units PaintData::TextDecoration consumes).
    change.selection_start = clamp_offset(buffer.selection_start());
    change.selection_end = clamp_offset(buffer.selection_end());

    dispatch_event_to(*target_, change);
    last_change_handled_ = change.handled || target_->has_event_binding(EventType::TextChange);
    ++change_events_;
}

bool TextInputRuntime::is_submit_enter(const Event& event) const {
    return event.type == EventType::KeyDown && event.key == key::kEnter && !event.repeat &&
           !controller_->multiline() && !has_modifier(event.modifiers, Modifier::Shift);
}

bool TextInputRuntime::dispatch_submit(Event& key_event) {
    const EditBuffer& buffer = controller_->buffer();
    const std::string_view value = buffer.text();

    Event submit;
    submit.type = EventType::TextSubmit;
    // The borrowed view points into the edit buffer and is valid for this dispatch only, like
    // `TextChange`; a listener that stores the value copies it.
    submit.text_view = value.data();
    submit.text_view_size = static_cast<std::uint32_t>(value.size());
    submit.set_text(value);
    submit.selection_start = clamp_offset(buffer.selection_start());
    submit.selection_end = clamp_offset(buffer.selection_end());
    // Carry the key's modifiers so a handler can tell Ctrl+Enter from Enter.
    submit.modifiers = key_event.modifiers;

    dispatch_event_to(*target_, submit);
    // A listener marks `handled` itself (a hand-written `on_event` can). The generated adapter
    // receives a read-only `Event`, so a bound `TextSubmit` on the field counts as consumed too,
    // the same rule `TextChange` uses for `last_change_handled_`; otherwise the editor keeps the
    // key, which for a single-line field inserts nothing anyway.
    return submit.handled || target_->has_event_binding(EventType::TextSubmit);
}

} // namespace tessera::ui::text
