// SPDX-License-Identifier: MIT
//
// Pointer shape of the Wayland window backend (issue #1081): wp_cursor_shape_v1.
//
// A Wayland client normally draws its own cursor from a theme (wl_shm buffers plus
// libwayland-cursor). wp_cursor_shape_manager_v1 lets it name a shape instead and leaves the theme,
// size and scale to the compositor, which is why this backend uses it and never binds wl_shm. A
// compositor without the global gets supports() == false and the pointer keeps the shape it has.
//
// The shape is per pointer enter: set_shape needs the serial of the latest wl_pointer.enter and the
// compositor forgets the shape when the pointer leaves, so the wanted shape is remembered here and
// re-sent on every enter. CursorShape::Hidden is wl_pointer.set_cursor with a null surface.
//
// Everything runs on the window's owning thread (the dispatch loop invokes the callbacks).

#pragma once

#include "tessera/hal/cursor.hpp"

#include <cstdint>

struct wl_registry;
struct wl_pointer;
struct wp_cursor_shape_manager_v1;
struct wp_cursor_shape_device_v1;

namespace tessera::hal::detail {

class WaylandCursor final {
public:
    WaylandCursor() = default;
    ~WaylandCursor();

    WaylandCursor(const WaylandCursor&) = delete;
    WaylandCursor& operator=(const WaylandCursor&) = delete;

    // Binds wp_cursor_shape_manager_v1 (a no-op when the build has no cursor-shape protocol).
    void bind_manager(wl_registry* registry, std::uint32_t name, std::uint32_t version);

    // True when the compositor offers the shape protocol.
    [[nodiscard]] bool supported() const noexcept {
        return manager_ != nullptr;
    }

    // The shape the application wants; reported back through WindowMetrics::cursor.
    [[nodiscard]] CursorShape shape() const noexcept {
        return shape_;
    }

    // The seat gained or lost its wl_pointer. The manager may be bound before or after it.
    void attach_pointer(wl_pointer* pointer);
    void detach_pointer() noexcept;

    // wl_pointer.enter / leave: the serial the next shape request must carry.
    void on_enter(std::uint32_t serial);
    void on_leave() noexcept;

    // Records the wanted shape and sends it when the pointer is inside the window.
    void set(CursorShape shape);

    // Releases the device and the manager. Safe twice.
    void destroy() noexcept;

private:
    void apply();
    void make_device();

    wp_cursor_shape_manager_v1* manager_ = nullptr;
    wp_cursor_shape_device_v1* device_ = nullptr;
    wl_pointer* pointer_ = nullptr;
    std::uint32_t enter_serial_ = 0;
    CursorShape shape_ = CursorShape::Default;
    bool inside_ = false;
};

} // namespace tessera::hal::detail
