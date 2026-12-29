// SPDX-License-Identifier: MIT
//
// Files dragged onto a Win32 window: an OLE `IDropTarget` that reads `CF_HDROP`
// (docs/specs/drag-and-drop-v1.md section 9). The window is registered only while enabled, so OLE
// is not initialized for an application that has no file drop target. OLE calls the target on the
// window's own thread, from its message pump, so the queue keeps one producer.

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif

#include "tessera/ui/input.hpp"

#include <windows.h>

namespace tessera::hal::detail {

class Win32DropTarget;

// Every call is made on the thread that owns the window.
class Win32FileDrop {
public:
    Win32FileDrop() = default;
    ~Win32FileDrop();
    Win32FileDrop(const Win32FileDrop&) = delete;
    Win32FileDrop& operator=(const Win32FileDrop&) = delete;

    void set_queue(ui::InputQueue* queue);
    // Registers or revokes the drop target of `window`. A thread that is already in a
    // multithreaded COM apartment cannot host OLE drag and drop; the window then takes no files.
    void set_enabled(HWND window, bool enabled);
    // Revokes the target and leaves OLE. Call before the window is destroyed.
    void detach();

private:
    void revoke();

    ui::InputQueue* queue_ = nullptr;
    Win32DropTarget* target_ = nullptr; // one COM reference of our own
    HWND window_ = nullptr;             // non-null while registered
    bool ole_ = false;                  // this object owes an OleUninitialize
};

} // namespace tessera::hal::detail
