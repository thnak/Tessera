// SPDX-License-Identifier: MIT
//
// wl_seat input of the Wayland window backend (issue #155 follow-up).
//
// Binds the first wl_seat, follows its capabilities (pointer and keyboard appear and disappear at
// runtime), and normalizes wl_pointer/wl_keyboard events into ui::InputEvent in logical pixels. The
// window is one wl_surface, so surface-local coordinates are window coordinates; at the backend's
// integer scale 1.0 they need no division. Everything runs on the window's owning thread (the
// dispatch loop invokes the listeners), so the queue's single producer is the UI thread.
//
// Keyboard text and layout come from xkbcommon (window_wayland_xkb.hpp) when the keymap fd is
// readable, with the evdev scancode map as the fallback. The compositor only sends repeat_info;
// the client repeats (window_wayland_key_repeat.hpp), driven by tick() from the window's pump.
//
// wl_touch contacts normalize like the X11 XI2 touch path (x11::TouchTracker: stable pointer ids,
// PointerKind::Touch, first contact primary). The pointer shape goes through WaylandCursor.
//
// Not here (follow-ups): pointer constraints. IME is window_wayland_text_input.hpp.

#pragma once

#include "tessera/ui/input.hpp"
#include "window_wayland_cursor.hpp"
#include "window_wayland_key_repeat.hpp"
#include "window_wayland_xkb.hpp"
#include "x11_xi2_translation.hpp"

#include <cstdint>

struct wl_registry;
struct wl_seat;
struct wl_pointer;
struct wl_keyboard;
struct wl_touch;

namespace tessera::hal::detail {

class WaylandSeat final {
public:
    WaylandSeat() = default;
    ~WaylandSeat();

    WaylandSeat(const WaylandSeat&) = delete;
    WaylandSeat& operator=(const WaylandSeat&) = delete;

    // Binds the first advertised wl_seat; later ones are ignored (single-seat window).
    void bind(wl_registry* registry, std::uint32_t name, std::uint32_t version);

    void set_queue(ui::InputQueue* queue) noexcept {
        queue_ = queue;
    }

    // True while the queue holds input the application has not consumed; a wait uses this to wake.
    [[nodiscard]] bool pending() const;

    [[nodiscard]] bool has_pointer() const noexcept {
        return pointer_ != nullptr;
    }
    [[nodiscard]] bool has_keyboard() const noexcept {
        return keyboard_ != nullptr;
    }
    [[nodiscard]] bool has_touch() const noexcept {
        return touch_ != nullptr;
    }

    // Pointer shape (wp_cursor_shape_v1). bind_cursor_shape is called for that registry global.
    void bind_cursor_shape(wl_registry* registry, std::uint32_t name, std::uint32_t version) {
        cursor_.bind_manager(registry, name, version);
    }
    void set_cursor(CursorShape shape) {
        cursor_.set(shape);
    }
    [[nodiscard]] bool supports_cursor() const noexcept {
        return cursor_.supported();
    }
    [[nodiscard]] CursorShape cursor_shape() const noexcept {
        return cursor_.shape();
    }

    // Emits the key repeats that are due now. Called from the window's pump so a wait that wakes on
    // repeat_deadline() finds them queued.
    void tick();

    // When the next key repeat is due on the steady clock; +infinity when no key repeats.
    [[nodiscard]] double repeat_deadline() const noexcept {
        return repeater_.next_deadline();
    }

    // The bound wl_seat (null before bind), for protocols that hang off it such as text input.
    [[nodiscard]] wl_seat* handle() const noexcept {
        return seat_;
    }

    // Releases the devices and the seat. Safe twice.
    void destroy() noexcept;

private:
    friend struct WaylandSeatCallbacks;

    void on_capabilities(std::uint32_t capabilities);
    void on_pointer_enter(std::uint32_t serial, double x, double y);
    void on_pointer_leave();
    void on_pointer_motion(double x, double y);
    void on_pointer_button(std::uint32_t code, bool pressed);
    void on_pointer_axis(std::uint32_t axis, double value);
    void on_keyboard_enter();
    void on_keyboard_leave();
    void on_keymap(std::uint32_t format, int fd, std::uint32_t size);
    void on_key(std::uint32_t code, bool pressed);
    void on_touch(x11::TouchPhase phase, std::int32_t id, double x, double y);
    void on_touch_cancel();
    void on_modifiers(std::uint32_t depressed, std::uint32_t latched, std::uint32_t locked,
                      std::uint32_t group);
    void push_key_down(std::uint32_t code, bool repeat);
    void push_text(const XkbTyped& typed);
    [[nodiscard]] ui::KeyCode key_for(std::uint32_t code) const;

    void push(ui::InputEvent event) const;
    [[nodiscard]] ui::InputEvent pointer_event(ui::InputEventType type, double x, double y);
    void cancel_pointer();
    void drop_pointer() noexcept;
    void drop_keyboard() noexcept;
    void drop_touch() noexcept;

    ui::InputQueue* queue_ = nullptr;
    wl_seat* seat_ = nullptr;
    wl_pointer* pointer_ = nullptr;
    wl_keyboard* keyboard_ = nullptr;
    wl_touch* touch_ = nullptr;
    std::uint32_t version_ = 0;
    std::uint32_t buttons_down_ = 0;
    ui::Modifier modifiers_ = ui::Modifier::None;
    WaylandCursor cursor_;
    x11::TouchTracker touches_;
    XkbKeyboard xkb_;
    wayland::KeyRepeater repeater_;
    XkbTyped repeat_text_; // what the repeating key typed on its first press, replayed per repeat
    float last_x_ = 0.0F;
    float last_y_ = 0.0F;
    bool has_last_ = false;
};

} // namespace tessera::hal::detail
