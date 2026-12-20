// SPDX-License-Identifier: MIT

// The process's one Win32 connection (ADR-142): owns the window class, the message pump and the
// peers registered for WM_QUIT. Windows borrow it and never register a class or pump messages for
// the process themselves.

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

#include <cstddef>
#include <windows.h>

namespace tessera::hal::detail {

// The one window class name the process registers (Tessera.Hal.Window).
inline constexpr wchar_t kWin32WindowClassName[] = L"Tessera.Hal.Window";

// Implemented by each Win32 window. The connection calls these on the UI thread after dispatch.
class Win32Peer {
public:
    virtual ~Win32Peer() = default;
    virtual LRESULT win32_handle_message(HWND window, UINT message, WPARAM wparam,
                                         LPARAM lparam) = 0;
    // The application's raw filter (issue #1849), called before Tessera handles `message`.
    // True when the app consumed it, in which case the window's own handler is skipped.
    virtual bool win32_raw_filter(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        (void)window;
        (void)message;
        (void)wparam;
        (void)lparam;
        return false;
    }
    [[nodiscard]] virtual bool win32_has_pending_events() const = 0;
    virtual void win32_request_close() = 0;
};

class Win32Connection final {
public:
    Win32Connection();
    ~Win32Connection();

    Win32Connection(const Win32Connection&) = delete;
    Win32Connection& operator=(const Win32Connection&) = delete;

    [[nodiscard]] bool valid() const noexcept {
        return registered_;
    }
    void add_peer(Win32Peer* peer) noexcept;
    void remove_peer(Win32Peer* peer) noexcept;
    // Drains queued thread/window messages into the windows. Never blocks.
    void pump_events();
    // True when any peer has normalized events, input, redraw or pending close; the loop then skips
    // its wait so a wake is not slept through.
    [[nodiscard]] bool has_pending_events() const;

private:
    static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);

    bool registered_ = false;
    Win32Peer* peers_[16] = {};
    std::size_t peer_count_ = 0;
};

} // namespace tessera::hal::detail
