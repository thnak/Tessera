// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/file_drop.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <cstdint>
#include <string>

// What a drag source and a drop target tell the drag session (ADR-091, drag-and-drop-v1.md). The
// same targets take files dragged in from the operating system. The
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
    FileEnter = 3,
    FileLeave = 4,
    FilesRejected = 5,
    // The first of kMaxDropFiles consecutive kinds, one per dropped file.
    File = 6,
};

inline constexpr std::uint32_t kDragBindingBase = 0xF0000000U;
// The bindings of one entry, so a new `DragEventKind` cannot reach the next entry's.
inline constexpr std::uint32_t kDragBindingStride = 32;
static_assert(static_cast<std::uint32_t>(DragEventKind::File) + kMaxDropFiles <=
              kDragBindingStride);

struct DragEntry {
    Node* node = nullptr;
    NodeId node_id = 0;
    // Only a target of the same group accepts a source; the hooks default it to "default".
    std::string group;
    bool disabled = false;
    std::uint32_t serial = 0;
    // The session this entry is registered with, null when it is not.
    DragSession* session = nullptr;

    // `file` is the index of the dropped file and only goes with `DragEventKind::File`.
    [[nodiscard]] std::uint32_t binding(DragEventKind kind, std::uint32_t file = 0) const {
        return kDragBindingBase + serial * kDragBindingStride + static_cast<std::uint32_t>(kind) +
               file;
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
    // True when this target takes files from the operating system.
    bool accepts_files = false;
    std::string accept; // the extensions a dropped file may have; empty: any
    // The last drop: the source's id and the point in the target's box.
    std::string drop_id;
    float drop_x = 0.0f;
    float drop_y = 0.0f;
    // The files of the last file drop.
    FileList dropped;
};

} // namespace tessera::ui
