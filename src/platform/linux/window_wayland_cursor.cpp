// SPDX-License-Identifier: MIT
//
// wp_cursor_shape_v1 pointer shapes. See window_wayland_cursor.hpp.

#include "window_wayland_cursor.hpp"

#include <algorithm>
#include <wayland-client.h>
#ifdef TESSERA_HAS_WAYLAND_CURSOR_SHAPE
#include "cursor-shape-client-protocol.h"
#endif

namespace tessera::hal::detail {

#ifdef TESSERA_HAS_WAYLAND_CURSOR_SHAPE
namespace {

constexpr std::uint32_t kCursorShapeVersion = 1;

// CSS names to the protocol enum. The resize cursors map one to one; Hidden has no entry because it
// is a null-surface wl_pointer.set_cursor, not a shape.
std::uint32_t protocol_shape(CursorShape shape) noexcept {
    using S = CursorShape;
    switch (shape) {
    case S::Default:
    case S::Hidden:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
    case S::ContextMenu:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CONTEXT_MENU;
    case S::Help:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_HELP;
    case S::Pointer:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER;
    case S::Progress:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_PROGRESS;
    case S::Wait:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_WAIT;
    case S::Cell:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CELL;
    case S::Crosshair:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CROSSHAIR;
    case S::Text:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT;
    case S::VerticalText:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_VERTICAL_TEXT;
    case S::Alias:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ALIAS;
    case S::Copy:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_COPY;
    case S::Move:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_MOVE;
    case S::NoDrop:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NO_DROP;
    case S::NotAllowed:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NOT_ALLOWED;
    case S::Grab:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRAB;
    case S::Grabbing:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRABBING;
    case S::AllScroll:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ALL_SCROLL;
    case S::ZoomIn:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ZOOM_IN;
    case S::ZoomOut:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ZOOM_OUT;
    case S::ResizeN:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_N_RESIZE;
    case S::ResizeE:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_E_RESIZE;
    case S::ResizeS:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_S_RESIZE;
    case S::ResizeW:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_W_RESIZE;
    case S::ResizeNe:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NE_RESIZE;
    case S::ResizeNw:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NW_RESIZE;
    case S::ResizeSe:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SE_RESIZE;
    case S::ResizeSw:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SW_RESIZE;
    case S::ResizeNs:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE;
    case S::ResizeEw:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE;
    case S::ResizeNesw:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NESW_RESIZE;
    case S::ResizeNwse:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NWSE_RESIZE;
    case S::ColResize:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_COL_RESIZE;
    case S::RowResize:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ROW_RESIZE;
    }
    return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
}

} // namespace
#endif

WaylandCursor::~WaylandCursor() {
    destroy();
}

void WaylandCursor::bind_manager([[maybe_unused]] wl_registry* registry,
                                 [[maybe_unused]] std::uint32_t name,
                                 [[maybe_unused]] std::uint32_t version) {
#ifdef TESSERA_HAS_WAYLAND_CURSOR_SHAPE
    if (manager_ != nullptr || registry == nullptr) {
        return;
    }
    manager_ = static_cast<wp_cursor_shape_manager_v1*>(
        wl_registry_bind(registry, name, &wp_cursor_shape_manager_v1_interface,
                         std::min(version, kCursorShapeVersion)));
    make_device();
    apply();
#endif
}

void WaylandCursor::make_device() {
#ifdef TESSERA_HAS_WAYLAND_CURSOR_SHAPE
    if (manager_ != nullptr && pointer_ != nullptr && device_ == nullptr) {
        device_ = wp_cursor_shape_manager_v1_get_pointer(manager_, pointer_);
    }
#endif
}

void WaylandCursor::attach_pointer(wl_pointer* pointer) {
    pointer_ = pointer;
    inside_ = false;
    make_device();
}

void WaylandCursor::detach_pointer() noexcept {
#ifdef TESSERA_HAS_WAYLAND_CURSOR_SHAPE
    if (device_ != nullptr) {
        wp_cursor_shape_device_v1_destroy(device_);
        device_ = nullptr;
    }
#endif
    pointer_ = nullptr;
    inside_ = false;
}

void WaylandCursor::on_enter(std::uint32_t serial) {
    enter_serial_ = serial;
    inside_ = true;
    apply(); // the compositor forgot the shape when the pointer last left
}

void WaylandCursor::on_leave() noexcept {
    inside_ = false;
}

void WaylandCursor::set(CursorShape shape) {
    shape_ = shape;
    apply();
}

void WaylandCursor::apply() {
    if (!inside_ || pointer_ == nullptr) {
        return;
    }
    if (shape_ == CursorShape::Hidden) {
        wl_pointer_set_cursor(pointer_, enter_serial_, nullptr, 0, 0);
        return;
    }
#ifdef TESSERA_HAS_WAYLAND_CURSOR_SHAPE
    if (device_ != nullptr) {
        wp_cursor_shape_device_v1_set_shape(device_, enter_serial_, protocol_shape(shape_));
    }
#endif
}

void WaylandCursor::destroy() noexcept {
    detach_pointer();
#ifdef TESSERA_HAS_WAYLAND_CURSOR_SHAPE
    if (manager_ != nullptr) {
        wp_cursor_shape_manager_v1_destroy(manager_);
        manager_ = nullptr;
    }
#endif
}

} // namespace tessera::hal::detail
