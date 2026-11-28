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
// Not here (follow-ups): wl_touch, cursor shape, key repeat (the compositor only sends
// repeat_info; the client repeats), and xkbcommon text/layout (see
// window_wayland_input_translation.hpp).

#pragma once

#include "tessera/ui/input.hpp"

#include <cstdint>

struct wl_registry;
struct wl_seat;
struct wl_pointer;
struct wl_keyboard;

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

    // Releases the devices and the seat. Safe twice.
    void destroy() noexcept;

private:
    friend struct WaylandSeatCallbacks;

    void on_capabilities(std::uint32_t capabilities);
    void on_pointer_enter(double x, double y);
    void on_pointer_leave();
    void on_pointer_motion(double x, double y);
    void on_pointer_button(std::uint32_t code, bool pressed);
    void on_pointer_axis(std::uint32_t axis, double value);
    void on_keyboard_enter();
    void on_keyboard_leave();
    void on_key(std::uint32_t code, bool pressed);
    void on_modifiers(std::uint32_t mask);

    void push(ui::InputEvent event) const;
    [[nodiscard]] ui::InputEvent pointer_event(ui::InputEventType type, double x, double y);
    void cancel_pointer();
    void drop_pointer() noexcept;
    void drop_keyboard() noexcept;

    ui::InputQueue* queue_ = nullptr;
    wl_seat* seat_ = nullptr;
    wl_pointer* pointer_ = nullptr;
    wl_keyboard* keyboard_ = nullptr;
    std::uint32_t version_ = 0;
    std::uint32_t buttons_down_ = 0;
    ui::Modifier modifiers_ = ui::Modifier::None;
    float last_x_ = 0.0F;
    float last_y_ = 0.0F;
    bool has_last_ = false;
};

} // namespace tessera::hal::detail
