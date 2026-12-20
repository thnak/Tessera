// SPDX-License-Identifier: MIT

#include "win32_connection.hpp"
#include "window_guard_win.hpp"

#include <iterator>

namespace tessera::hal::detail {

Win32Connection::Win32Connection() {
    // The process must be per-monitor DPI aware before the first window exists; a host may have
    // already selected awareness, so a failure here is not fatal.
    (void)SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    WNDCLASSEXW window_class{};
    window_class.cbSize = static_cast<UINT>(sizeof(window_class));
    window_class.style = CS_DBLCLKS;
    window_class.lpfnWndProc = &Win32Connection::window_proc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // IDC_ARROW
    window_class.lpszClassName = kWin32WindowClassName;
    registered_ =
        RegisterClassExW(&window_class) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

Win32Connection::~Win32Connection() = default;

void Win32Connection::add_peer(Win32Peer* peer) noexcept {
    if (peer == nullptr || peer_count_ >= std::size(peers_)) {
        return;
    }
    peers_[peer_count_++] = peer;
}

void Win32Connection::remove_peer(Win32Peer* peer) noexcept {
    if (peer == nullptr) {
        return;
    }
    for (std::size_t index = 0; index < peer_count_; ++index) {
        if (peers_[index] != peer) {
            continue;
        }
        for (std::size_t move = index; move + 1 < peer_count_; ++move) {
            peers_[move] = peers_[move + 1];
        }
        --peer_count_;
        peers_[peer_count_] = nullptr;
        return;
    }
}

LRESULT CALLBACK Win32Connection::window_proc(HWND window, UINT message, WPARAM wparam,
                                              LPARAM lparam) {
    Win32Peer* peer = nullptr;
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        peer = static_cast<Win32Peer*>(create->lpCreateParams);
        if (peer != nullptr) {
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(peer));
        }
    } else {
        peer = reinterpret_cast<Win32Peer*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    }
    if (peer == nullptr) {
        return DefWindowProcW(window, message, wparam, lparam);
    }
    return win32_guarded_message(window, message, wparam, lparam, [&] {
        // The app's raw filter sees the message before Tessera (issue #1849); a consumed message is
        // answered with 0 and never reaches the window's handler. It stays inside the guard so a
        // filter that misbehaves degrades to the default behaviour instead of unwinding through
        // user32.
        if (peer->win32_raw_filter(window, message, wparam, lparam)) {
            return static_cast<LRESULT>(0);
        }
        return peer->win32_handle_message(window, message, wparam, lparam);
    });
}

void Win32Connection::pump_events() {
    if (!registered_) {
        return;
    }
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != FALSE) {
        if (message.message == WM_QUIT) {
            // Thread shutdown has no HWND; surface it as the normalized shutdown event on every
            // live window, the same path a posted WM_CLOSE takes.
            const std::size_t count = peer_count_;
            for (std::size_t index = 0; index < count && index < peer_count_; ++index) {
                if (peers_[index] != nullptr) {
                    peers_[index]->win32_request_close();
                }
            }
            continue;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

bool Win32Connection::has_pending_events() const {
    for (std::size_t index = 0; index < peer_count_; ++index) {
        if (peers_[index] != nullptr && peers_[index]->win32_has_pending_events()) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::hal::detail
