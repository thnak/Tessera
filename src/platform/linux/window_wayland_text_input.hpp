// SPDX-License-Identifier: MIT
//
// zwp_text_input_v3 IME of the Wayland window backend (issue #1088).
//
// The input method (IBus, fcitx5, the compositor's own) talks to the client through this protocol:
// it sends pre-edit text, committed text and surrounding-text deletions as a double-buffered batch
// closed by `done`, and the client reports the caret rectangle so the candidate popup can anchor.
//
// Normalization reuses the X11 pre-edit state machine (x11_ime_composition.hpp), so both backends
// deliver the same contract (docs/specs/text-editing-v1.md section 4): CompositionStart/Update/End
// with a bounded UTF-8 payload and a byte caret, and committed text as EditText delivered before
// the CompositionEnd that closes the composition.
//
// Enablement: the protocol enables a text input per focus. The HAL has no "a text field is
// focused" call (only set_text_input_rect), so the input is enabled whenever the compositor gives
// the surface text-input focus (`enter`) and disabled on `leave`.
//
// Surrounding text (issue #1095): the window publishes the focused field's text around the caret
// and its purpose, sent on the next commit (and replayed on enable). An input method's
// delete_surrounding_text becomes InputEventType::DeleteSurrounding (bytes before/after the caret),
// delivered before the commit_string of the same `done`, as the protocol orders them. The change
// cause tells the compositor whether the text changed because of the input method or not.
//
// Everything runs on the window's owning thread, like the seat.

#pragma once

#include "tessera/hal/text_input.hpp"
#include "tessera/ui/input.hpp"
#include "x11_ime_composition.hpp"

#include <cstdint>
#include <string>

struct wl_registry;
struct wl_seat;
struct zwp_text_input_manager_v3;
struct zwp_text_input_v3;

namespace tessera::hal::detail {

class WaylandTextInput final {
public:
    WaylandTextInput() = default;
    ~WaylandTextInput();

    WaylandTextInput(const WaylandTextInput&) = delete;
    WaylandTextInput& operator=(const WaylandTextInput&) = delete;

    void set_queue(ui::InputQueue* queue) noexcept {
        queue_ = queue;
    }

    // Binds the first zwp_text_input_manager_v3 the compositor advertises.
    void bind_manager(wl_registry* registry, std::uint32_t name, std::uint32_t version);

    // Creates the per-seat text input once both the manager and the seat exist; either order works.
    void attach_seat(wl_seat* seat);

    // Caret rectangle in surface-local logical pixels. Sent on the next commit while the input is
    // enabled, and replayed on every enable (enable resets the compositor-side state).
    void set_cursor_rect(float x, float y, float width, float height);

    // Text around the caret, truncated to the protocol's 4000 bytes on character boundaries around
    // the caret. Sent on the next commit while enabled; replayed on every enable.
    void set_surrounding(const std::string& text, std::uint32_t cursor, std::uint32_t anchor);

    // Content type of the focused field (password, number, ...). Replayed on every enable.
    void set_purpose(hal::TextInputPurpose purpose);

    // True between the compositor's enter and leave (the input is enabled).
    [[nodiscard]] bool enabled() const noexcept {
        return enabled_;
    }
    // True while a pre-edit is on screen.
    [[nodiscard]] bool composing() const noexcept {
        return composition_.composing();
    }

    // Destroys the text input and the manager. Safe twice.
    void destroy() noexcept;

private:
    friend struct WaylandTextInputCallbacks;

    struct Rect {
        std::int32_t x = 0;
        std::int32_t y = 0;
        std::int32_t width = 0;
        std::int32_t height = 0;
        friend bool operator==(const Rect&, const Rect&) = default;
    };

    void on_enter();
    void on_leave();
    void on_preedit(const char* text, std::int32_t cursor_begin);
    void on_commit(const char* text);
    void on_delete(std::uint32_t before, std::uint32_t after);
    void on_done();

    void send_enable();
    void send_cursor_rect();
    void send_content_type();
    bool send_surrounding();
    void push(ui::InputEvent event) const;
    void push_all(const hal::x11::CompositionOutput& output) const;
    void push_committed(const std::string& text) const;

    ui::InputQueue* queue_ = nullptr;
    zwp_text_input_manager_v3* manager_ = nullptr;
    zwp_text_input_v3* input_ = nullptr;
    hal::x11::CompositionState composition_;
    // The batch being collected between two `done` events; reset after each one.
    std::string pending_preedit_;
    std::string pending_commit_;
    std::int32_t pending_cursor_begin_ = -1;
    std::uint32_t pending_delete_before_ = 0;
    std::uint32_t pending_delete_after_ = 0;
    std::string surrounding_;
    std::uint32_t surrounding_cursor_ = 0;
    std::uint32_t surrounding_anchor_ = 0;
    std::string sent_surrounding_;
    std::uint32_t sent_cursor_ = 0;
    std::uint32_t sent_anchor_ = 0;
    bool has_surrounding_ = false;
    bool surrounding_sent_ = false;
    // Set when the last `done` changed the text (commit or delete), consumed by the next
    // surrounding publish as the change cause.
    bool input_method_edit_ = false;
    hal::TextInputPurpose purpose_ = hal::TextInputPurpose::Normal;
    Rect rect_;
    Rect sent_rect_;
    bool has_rect_ = false;
    bool enabled_ = false;
};

} // namespace tessera::hal::detail
