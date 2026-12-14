// SPDX-License-Identifier: MIT
//
// Pointer forwarding for CanvasHost (issue #1704, docs/design/canvas-seam.md section 5): the
// surface-facing half of the host, split from canvas_host.cpp at the file-size limit. The host
// installs four node bindings at registration (PointerDown/Move/Up/Cancel) whose context is the
// surface itself; the thunk maps the node-space scene event a generated binding receives into a
// CanvasPointerEvent snapshot and delivers it through `CanvasSurface::on_pointer` (virtual wins,
// else the PointerFn callback - the same precedence `draw` documents). The surface pointer is
// identity-stable across the host's entry-vector growth, and every teardown route (detach,
// detach_surface, the surface and host destructors) removes exactly the installed contexts, so a
// thunk can never outlive the surface it names. The node's binding table is shared with
// TSX-generated bindings under one cap: a failed install degrades forwarding only - paint, the
// primary contract, is unaffected, and `pointer_input_installed` reports how much landed.

#include "tessera/ui/canvas/canvas_host.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"

namespace tessera::ui::canvas {
namespace {

// The four forwarded phases and the scene type each one binds. Index order is the Entry bit order.
constexpr EventType kForwardedTypes[4] = {EventType::PointerDown, EventType::PointerMove,
                                          EventType::PointerUp, EventType::PointerCancel};

} // namespace

} // namespace tessera::ui::canvas

namespace tessera::ui {

// The host's pointer-forwarding thunk, declared a friend of CanvasSurface so it can count the
// delivery before `on_pointer` runs (canvas_host_input.cpp's install wires it to the node's
// PointerDown/Move/Up/Cancel bindings with the surface itself as the context).
void canvas_forward_pointer(void* context, const Event& event) {
    auto* surface = static_cast<canvas::CanvasSurface*>(context);
    if (surface == nullptr) {
        return;
    }
    const canvas::CanvasPointerEvent::Phase phase =
        event.type == EventType::PointerDown   ? canvas::CanvasPointerEvent::Phase::Down
        : event.type == EventType::PointerMove ? canvas::CanvasPointerEvent::Phase::Move
        : event.type == EventType::PointerUp   ? canvas::CanvasPointerEvent::Phase::Up
                                               : canvas::CanvasPointerEvent::Phase::Cancel;
    canvas::CanvasPointerEvent delivery;
    delivery.x = event.x;
    delivery.y = event.y;
    delivery.width = event.box_width;
    delivery.height = event.box_height;
    delivery.pointer_id = event.pointer_id;
    delivery.pointer_kind = event.pointer_kind;
    delivery.button = event.button;
    delivery.pressure = event.pressure;
    delivery.timestamp_s = event.timestamp_s;
    delivery.is_primary = event.is_primary;
    delivery.modifiers = event.modifiers;
    delivery.phase = phase;
    surface->note_pointer();
    surface->on_pointer(delivery);
}

} // namespace tessera::ui

namespace tessera::ui::canvas {

// Installs the forwarding bindings for one fresh entry and records which landed. Best-effort by
// design: the table cap is shared with generated bindings, and whichever installs keep working.
void CanvasHost::install_pointer_forwarding(Entry& entry) {
    entry.pointer_bound = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        if (entry.node->bind_event(kForwardedTypes[i], &ui::canvas_forward_pointer,
                                   entry.surface)) {
            entry.pointer_bound = static_cast<std::uint8_t>(entry.pointer_bound | (1u << i));
        }
    }
}

// Removes exactly the bindings this entry installed: context-checked, so a user's own
// same-type binding (installed before or after ours) is never the one taken out.
void CanvasHost::remove_pointer_forwarding(Entry& entry) noexcept {
    for (std::size_t i = 0; i < 4; ++i) {
        if ((entry.pointer_bound & (1u << i)) != 0u) {
            (void)entry.node->unbind_event(kForwardedTypes[i], entry.surface);
        }
    }
    entry.pointer_bound = 0;
}

std::size_t CanvasHost::pointer_input_installed(const CanvasSurface& surface) const noexcept {
    for (const Entry& entry : entries_) {
        if (entry.surface == &surface) {
            std::size_t installed = 0;
            for (std::size_t i = 0; i < 4; ++i) {
                if ((entry.pointer_bound & (1u << i)) != 0u) {
                    ++installed;
                }
            }
            return installed;
        }
    }
    return 0;
}

} // namespace tessera::ui::canvas
