// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/hal/clipboard.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/text/composition_state.hpp"
#include "tessera/ui/text/edit_buffer.hpp"
#include "tessera/ui/text/edit_history.hpp"
#include "tessera/ui/text/edit_keymap.hpp"
#include "tessera/ui/text/hit_test.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::ui::text {

// Owns one editable field's text state and turns normalized scene input into editing commands
// (docs/specs/text-editing-v1.md section 12). The app/custom element owns the controller and
// forwards the focused node's events from its `on_event`:
//
//     if (controller.handle_event(event)) { /* changed / composing accessors updated */ }
//
// Handled events are marked `event.handled = true`. `prevent_default` is honoured first: an event
// that already carries `prevent_default` or `handled` is ignored, so a custom element suppresses
// the built-in editor by setting either flag before forwarding (or by not forwarding at all).
// Pointer/focus handling stays with the scene; this slice has no scene-graph changes.
// Key policy: Ctrl+Z undoes, Ctrl+Shift+Z and Ctrl+Y redo (the Windows/Linux convention; macOS
// uses Cmd+Z/Cmd+Shift+Z, which the platform layer maps onto the same normalized Control chord -
// see docs/specs/text-editing-v1.md section 12). A chord is consumed (handled) only when it
// actually changes the buffer, so an app can fall back to its own handling when the stack is empty;
// read-only fields ignore the chords. Alt/Meta combinations are not touched.
class EditController {
public:
    explicit EditController(std::size_t max_bytes = kMaxEditTextBytes,
                            EditHistoryConfig history_config = {});

    [[nodiscard]] EditBuffer& buffer() {
        return buffer_;
    }
    [[nodiscard]] const EditBuffer& buffer() const {
        return buffer_;
    }

    void set_read_only(bool read_only) {
        read_only_ = read_only;
    }
    [[nodiscard]] bool read_only() const {
        return read_only_;
    }
    // Multi-line fields accept Enter as a newline; single-line fields ignore it (submit is a form
    // concern and deferred).
    void set_multiline(bool multiline) {
        multiline_ = multiline;
    }
    [[nodiscard]] bool multiline() const {
        return multiline_;
    }

    // Composition (IME preedit) state. The preedit text is not part of the buffer until an
    // `EditText` commits it; `CompositionEnd` without a commit cancels and restores the state.
    // The state itself lives in CompositionState (composition_state.hpp), which owns the invariant.
    [[nodiscard]] bool composing() const {
        return composition_.active();
    }
    [[nodiscard]] std::string_view preedit() const {
        return composition_.preedit();
    }
    [[nodiscard]] EditOffset composition_start() const {
        return composition_.start();
    }
    [[nodiscard]] EditOffset composition_end() const {
        return composition_.end();
    }
    // The current IME composition for decoration emission (additive; task-72). `begin`/`end` are
    // the half-open buffer bytes the composition replaces (equal offsets = insertion at `begin`),
    // `text` is the uncommitted preedit bytes (borrowed until the next command) and `active` is
    // true between `CompositionStart` and the commit/cancel. Paint consumes this through
    // `TextDecoration::composition_active/preedit_*`; the commit path is unchanged (one
    // `TextChange` per committed edit).
    using PreeditRange = text::PreeditRange;
    [[nodiscard]] PreeditRange preedit_range() const {
        return composition_.range(buffer_.caret());
    }

    // Set the controlled value from app state (normalizes/truncates like EditBuffer::set_text);
    // cancels an active composition first.
    EditResult set_text(std::string_view text);

    // Consumes `Text`, `EditText`, `CompositionStart/Update/End`, and the editing `KeyDown` keys
    // (Backspace/Delete, arrows, Home/End, Ctrl+A, Enter in multi-line fields). Returns true when
    // the controller consumed the event (and set `event.handled`).
    bool handle_event(Event& event);

    // Point-to-caret integration (task-79): place collapses the selection and sets the caret;
    // extend keeps the anchor and moves the focus (Shift+click). Both take a `TextHit`; read-only
    // fields allow caret/selection moves without changing text.
    EditResult place_caret_at(TextHit hit);
    EditResult extend_selection_to(TextHit hit);
    // An input method's "delete surrounding text" (Wayland text-input-v3, issue #1130): removes
    // `before` bytes before the caret and `after` bytes after it as ONE committed edit. Counts
    // clamp to the buffer (the IME may have computed them from a stale surrounding-text publish)
    // and the range snaps to cluster boundaries. Returns false, changing nothing, for a read-only
    // field, an active composition (the preedit owns the caret then) or an empty range.
    bool delete_surrounding(std::size_t before, std::size_t after);
    // Selects the whole buffer. The platform's "Select all" action reaches this (a phone has no
    // Ctrl+A); the key chord goes through `run_command` instead, so both paths share one rule.
    EditResult select_all();

    // Result of the most recent command (NoChange until the first command).
    [[nodiscard]] const EditResult& last_result() const {
        return last_result_;
    }
    // True once for every change since the last call; the onChange wiring uses this to coalesce.
    bool take_changed() {
        const bool changed = changed_;
        changed_ = false;
        return changed;
    }
    // Number of committed text mutations: insert/replace/delete/backspace/delete, multi-line Enter,
    // and composition commits. Selection-only commands, preedit updates and the external
    // controlled-value `set_text` sync do not increment it. The runtime change-event layer
    // (text_input_runtime.hpp) turns each increment into one TextChange scene event.
    [[nodiscard]] std::uint64_t committed_edit_count() const {
        return committed_edits_;
    }
    // Undo/redo (docs/specs/text-editing-v1.md section 12): bounded snapshot history owned by the
    // controller. Undo/redo restore the text and the caret/selection, count as committed edits for
    // the TextChange runtime (the controlled value refreshes) but never push history themselves. A
    // new edit after undo truncates the redo tail; `set_text` clears the history (controlled sync
    // is not undoable); read-only fields ignore both commands.
    bool undo();
    bool redo();
    [[nodiscard]] bool can_undo() const {
        return history_.can_undo();
    }
    [[nodiscard]] bool can_redo() const {
        return history_.can_redo();
    }
    void clear_history() {
        history_.clear();
    }
    // Advances the deterministic coalescing window (call once per fixed-step tick). No wall clock.
    void tick(double now_seconds) {
        history_.tick(now_seconds);
    }
    [[nodiscard]] const EditHistory& history() const {
        return history_;
    }
    // Number of commands that changed the text, the selection or the caret since construction. The
    // caret blink owner compares this with its last seen value and calls CaretBlink::reset() on
    // typing/caret moves/selection changes (docs/specs/text-editing-v1.md section 12).
    [[nodiscard]] std::uint64_t activity_count() const {
        return activity_count_;
    }
    // Clipboard (docs/specs/text-editing-v1.md section 12): the controller never touches the OS.
    // Callers pass a `hal::Clipboard` seam; `set_clipboard` only wires the key chords to one
    // backend. Read-only allows copy (the clipboard is a read of the buffer), blocks cut/paste.
    // Exactly one undo step is recorded per cut/paste (kind Clipboard, never coalesced); copy never
    // changes the buffer or the history. `copy`/`cut` no-op without a selection; `paste` no-ops for
    // an empty clipboard or an Unsupported backend, and truncates at the buffer cap.
    struct ClipboardResult {
        bool changed = false; // clipboard written (copy/cut) or buffer changed (cut/paste)
        std::size_t bytes = 0;
        bool truncated = false;
        hal::ClipboardError error = hal::ClipboardError::None;
    };
    void set_clipboard(hal::Clipboard* clipboard) {
        clipboard_ = clipboard;
    }
    // Runs one editing command by name (issue #1327): the default context menu's items reach the
    // same rules as the key chords (`run_command` below), including read-only gating and the
    // one-undo-step clipboard rule. Returns true when the command changed something (the chord
    // rule), so a menu item with nothing to do stays a no-op rather than consuming. `clipboard`
    // is null on a host without one: copy/cut/paste then change nothing and return false.
    bool run(EditCommand command, hal::Clipboard* clipboard = nullptr) {
        if (clipboard != nullptr) {
            clipboard_ = clipboard;
        }
        return run_command(command);
    }
    // Whether clipboard text may leave this field (issue #1327): a secure field offers neither
    // Copy nor Cut (text-editing-v1 section 6). The owner sets it once from the field's `secure`
    // semantics; the key chords consult it too, so Ctrl+C in a password field never copies.
    void set_secure(bool secure) {
        secure_ = secure;
    }
    [[nodiscard]] bool secure() const {
        return secure_;
    }
    [[nodiscard]] ClipboardResult copy(hal::Clipboard& clipboard) const;
    ClipboardResult cut(hal::Clipboard& clipboard);
    ClipboardResult paste(hal::Clipboard& clipboard);
    // Blink policy helper: the caret blinks only in a focused, editable field with a collapsed
    // selection (platform-typical: a non-collapsed selection hides the caret). Feed the result to
    // CaretBlink::set_active(); read-only and unfocused fields keep the caret hidden.
    [[nodiscard]] bool caret_blink_active(bool focused) const {
        return focused && !read_only_ && !buffer_.has_selection();
    }

private:
    bool handle_key(Event& event);
    // Runs one key-map command. Returns true when the command was consumed; a no-op chord (empty
    // history, empty clipboard) returns false so the app can still act on it.
    bool run_command(EditCommand command);
    bool commit_text(std::string_view text);
    bool accept(EditResult result, bool text_edit = false);
    [[nodiscard]] EditSnapshot snapshot() const;
    bool record_mutation(const EditSnapshot& before, EditResult result, EditCommitKind kind);
    void restore(const EditSnapshot& snapshot);

    EditBuffer buffer_;
    EditHistory history_;
    CompositionState composition_;
    hal::Clipboard* clipboard_ = nullptr;
    bool read_only_ = false;
    bool multiline_ = false;
    bool secure_ = false;
    EditResult last_result_;
    bool changed_ = false;
    std::uint64_t committed_edits_ = 0;
    std::uint64_t activity_count_ = 0;
};

} // namespace tessera::ui::text
