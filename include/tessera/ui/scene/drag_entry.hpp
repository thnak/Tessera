// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"

#include <cstdint>
#include <string>

// What a drag source and a drop target tell the drag session (ADR-091, drag-and-drop-v1.md). The
// behaviors `useDraggable` and `useDropTarget` own these records and register them; the session
// only borrows them, so both sides unlink themselves and neither can outlive the other.
namespace tessera::ui {

class DragSession;

// The callbacks a session fires. Each is a binding id the owner of the component dispatches, from a
// range of its own: accelerators count up from 1 and window events use 0xFFFF0000.
enum class DragEventKind : std::uint8_t {
    Start = 0,
    End = 1,
    Drop = 2,
};

inline constexpr std::uint32_t kDragBindingBase = 0xF0000000U;

struct DragEntry {
    Node* node = nullptr;
    NodeId node_id = 0;
    // Only a target of the same group accepts a source; the hooks default it to "default".
    std::string group;
    bool disabled = false;
    std::uint32_t serial = 0;
    // The session this entry is registered with, null when it is not.
    DragSession* session = nullptr;

    [[nodiscard]] std::uint32_t binding(DragEventKind kind) const {
        return kDragBindingBase + serial * 4U + static_cast<std::uint32_t>(kind);
    }
};

struct DragSource : DragEntry {
    // The payload the drop target is handed.
    std::string id;
    bool dragging = false;
    // How the last session ended: true when a target took the drop.
    bool dropped = false;
};

struct DropTarget : DragEntry {
    bool over = false;
    // The last drop: the source's id and the point in the target's box.
    std::string drop_id;
    float drop_x = 0.0f;
    float drop_y = 0.0f;
};

} // namespace tessera::ui
