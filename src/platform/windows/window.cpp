// SPDX-License-Identifier: MIT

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

#include "tessera/hal/os_event.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/hal/window.hpp"
#include "win32_input.hpp"
#include "window_accessibility_win.hpp"
#include "window_backdrop.hpp"
#include "window_caption_win.hpp"
#include "window_cursor_win.hpp"
#include "window_display_win.hpp"
#include "window_event_queue.hpp"
#include "window_fullscreen_win.hpp"
#include "window_guard_win.hpp"
#include "window_live_frame_win.hpp"
#include "window_wait_win.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <windows.h>

namespace tessera::hal {
namespace {

// A press the OS answers with its modal move or size loop: the caption, or a sizing border.
bool is_move_or_size_press(WPARAM hit_test) noexcept {
    return hit_test == HTCAPTION || (hit_test >= HTLEFT && hit_test <= HTBOTTOMRIGHT);
}

using detail::EventQueue;

constexpr wchar_t kWindowClassName[] = L"Tessera.Hal.Window";
std::wstring widen(std::string_view text) {
    return detail::win32_widen(text);
}

class Win32Window final : public Window {
public:
    Win32Window() = default;

    ~Win32Window() override;

    Win32Window(const Win32Window&) = delete;
    Win32Window& operator=(const Win32Window&) = delete;

    bool create(const WindowDesc& desc);

    [[nodiscard]] WindowMetrics metrics() const override;
    [[nodiscard]] WindowSystem window_system() const noexcept override {
        return WindowSystem::Win32;
    }
    [[nodiscard]] double display_refresh_hz() const noexcept override;
    // OS appearance preferences (issue #187): color scheme and reduced motion, read from the OS.
    [[nodiscard]] AppearancePreference appearance() const noexcept override;
    std::size_t displays(std::span<DisplayInfo> displays) const override {
        return detail::query_win32_displays(displays);
    }
    [[nodiscard]] NativeWindowHandle native_handle() const override {
        return {nullptr, hwnd_};
    }
    [[nodiscard]] AccessibilityHostHandle accessibility_host_handle() const override {
        return {hwnd_};
    }
    std::size_t poll_events(std::span<WindowEvent> events) override;
    bool wait_for_events(double timeout_seconds) override;
    // The completion wake the idle wait joins (issue #842); borrowed from the host.
    void set_wake_source(WakeSource* source) override {
        wake_ = source;
    }
    [[nodiscard]] WakeSource* wake_source() const noexcept override {
        return wake_;
    }
    void show() override;
    void hide() override;
    void request_redraw() override;
    void close() override;
    void set_fullscreen(bool fullscreen) override;
    [[nodiscard]] bool supports_fullscreen() const noexcept override {
        return true;
    }
    void set_caption_regions(std::span<const CaptionRegion> regions) override;
    // Pointer shape (issue #191, window-chrome-v1.md section 8.5); WM_SETCURSOR re-installs it.
    void set_cursor(CursorShape shape) override;
    [[nodiscard]] bool supports_cursor() const noexcept override {
        return true;
    }
    void set_input_queue(ui::InputQueue* queue) override {
        input_.set_queue(queue);
    }
    void set_accessibility_root(AccessibilityRoot root) override {
        accessibility_root_ = root;
    }
    void set_live_frame_callback(std::function<void()> callback) override {
        live_frame_ = std::move(callback);
    }

private:
    static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT handle_message(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    void enqueue(WindowEventType type, EventReason reason = EventReason::Unspecified);
    void request_close();
    void run_live_frame();
    void pump_messages();
    [[nodiscard]] bool has_pending_events() const;

    HWND hwnd_ = nullptr;
    detail::Win32Parker parker_;
    WakeSource* wake_ = nullptr; // issue #842; null keeps the timer + message wait
    DWORD owner_thread_ = GetCurrentThreadId();
    EventQueue events_;
    Win32InputTranslator input_;
    AccessibilityRoot accessibility_root_{};
    bool focused_ = false;
    bool minimized_ = false;
    // Between WM_ENTERSIZEMOVE and WM_EXITSIZEMOVE the modal loop owns the thread, so `live_frame_`
    // renders from the size messages; `in_live_frame_` stops a pumped message re-entering it.
    bool in_size_move_ = false;
    // A caption or border press whose DefWindowProc loop is running: the timer is already on, but
    // WM_ENTERSIZEMOVE has not been sent yet (it waits for the first pointer move).
    bool in_nc_press_ = false;
    bool in_live_frame_ = false;
    std::function<void()> live_frame_;
    // The OS backdrop resolved at creation (glass-v1.md section 6), read only via WindowMetrics.
    BackdropResolution backdrop_{};
    // Full-screen bookkeeping (issue #232): the mode the platform resolved plus the placement to go
    // back to. Per-window state, so several windows can be full-screen independently (issue #228).
    detail::Win32FullscreenState fullscreen_{};
    // The framework's custom-caption regions, copied so the caller may pass a stack buffer (issue
    // #232, window-chrome-v1.md section 8.1). Reported through WindowMetrics too, so the engine and
    // the OS hit test see one list.
    detail::Win32CaptionState caption_{};
    // The pointer shape the app requested (issue #191). Installed on the change and re-installed
    // from WM_SETCURSOR; reported through WindowMetrics::cursor as the resolved value.
    CursorShape cursor_ = CursorShape::Default;
    bool initializing_ = true;
    bool applying_dpi_rect_ = false;
    // Per-window event sequence (section 3): monotonically increasing, stamped on every recorded
    // event so the consumer can discard a stale one.
    OsEventSequence sequence_{};
    // The monitor-device notification cookie from `RegisterDeviceNotificationW`; null when the
    // registration failed, in which case `WM_DISPLAYCHANGE` is the only display signal.
    HDEVNOTIFY display_notifications_ = nullptr;
    bool close_posted_ = false;
    bool close_requested_ = false;
    bool close_delivered_ = false;
};

LRESULT CALLBACK Win32Window::window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    Win32Window* instance = nullptr;
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        instance = static_cast<Win32Window*>(create->lpCreateParams);
        if (instance != nullptr) {
            instance->hwnd_ = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(instance));
        }
    } else {
        instance = reinterpret_cast<Win32Window*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    }

    if (instance == nullptr) {
        return DefWindowProcW(window, message, wparam, lparam);
    }
    return detail::win32_guarded_message(window, message, wparam, lparam, [&] {
        return instance->handle_message(window, message, wparam, lparam);
    });
}

bool Win32Window::create(const WindowDesc& desc) {
    if (desc.width == 0 || desc.height == 0) {
        return false;
    }
    // The process must be per-monitor DPI aware before the first window exists; a host may have
    // already selected awareness, so a failure here is not fatal.
    (void)SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    WNDCLASSEXW window_class{};
    window_class.cbSize = static_cast<UINT>(sizeof(window_class));
    window_class.style = CS_DBLCLKS;
    window_class.lpfnWndProc = &Win32Window::window_proc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // IDC_ARROW
    window_class.lpszClassName = kWindowClassName;
    if (RegisterClassExW(&window_class) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    const UINT dpi = GetDpiForSystem();
    const DWORD style = WS_OVERLAPPEDWINDOW;
    const DWORD ex_style = 0;
    // The create-time outer rectangle comes from the display TU (with the other DPI arithmetic) so
    // WindowDesc stays logical pixels on whichever monitor the window lands on.
    const RECT rect = detail::win32_outer_rect_for_logical(desc.width, desc.height, dpi, style);

    const std::wstring title = widen(desc.title);
    hwnd_ = CreateWindowExW(ex_style, kWindowClassName, title.empty() ? L"Tessera" : title.c_str(),
                            style, CW_USEDEFAULT, CW_USEDEFAULT,
                            static_cast<int>(rect.right - rect.left),
                            static_cast<int>(rect.bottom - rect.top), nullptr, nullptr,
                            GetModuleHandleW(nullptr), this);
    if (hwnd_ == nullptr) {
        return false;
    }

    // The initial monitor may not match the system DPI used above; normalize the client area so
    // WindowDesc stays logical pixels on the monitor the window actually landed on.
    detail::win32_normalize_client_size(hwnd_, desc.width, desc.height, dpi, style);
    // Monitor device notifications (WM_DEVICECHANGE) are what make a hotplug distinguishable from a
    // plain mode change; a failed registration leaves the WM_DISPLAYCHANGE path working.
    display_notifications_ = detail::register_win32_display_notifications(hwnd_);

    // The backdrop is applied before the window is shown, so the first visible frame already has
    // its material or its documented opaque fallback (window-chrome-v1.md C1/C7).
    backdrop_ =
        detail::apply_window_backdrop(hwnd_, desc.backdrop, desc.transparent, desc.win10_acrylic);

    if (desc.visible) {
        ShowWindow(hwnd_, SW_SHOW);
        UpdateWindow(hwnd_);
    }
    // Creation-time messages are state, not events: the runtime reads the initial metrics.
    initializing_ = false;
    events_.clear();
    return true;
}

Win32Window::~Win32Window() {
    // The display notification belongs to the window: unregister before it is destroyed.
    detail::unregister_win32_display_notifications(display_notifications_);
    display_notifications_ = nullptr;
    if (hwnd_ == nullptr) {
        return;
    }
    // DestroyWindow is only valid on the owning thread. A foreign-thread destructor detaches and
    // leaks the OS window rather than racing the owning thread's message loop.
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    if (GetCurrentThreadId() == owner_thread_) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

WindowMetrics Win32Window::metrics() const {
    WindowMetrics metrics;
    if (hwnd_ == nullptr) {
        metrics.focused = false;
        return metrics;
    }

    RECT client{};
    if (GetClientRect(hwnd_, &client) == FALSE) {
        return metrics;
    }
    const UINT dpi = detail::win32_window_dpi(hwnd_);
    metrics.physical_width =
        static_cast<std::uint32_t>(std::max<LONG>(client.right - client.left, 0));
    metrics.physical_height =
        static_cast<std::uint32_t>(std::max<LONG>(client.bottom - client.top, 0));
    metrics.logical_width = detail::win32_logical_from_physical(metrics.physical_width, dpi);
    metrics.logical_height = detail::win32_logical_from_physical(metrics.physical_height, dpi);
    metrics.dpi_scale = detail::win32_dpi_scale(dpi);
    metrics.focused = focused_;
    metrics.minimized = IsIconic(hwnd_) != FALSE;
    metrics.backdrop = backdrop_.material;
    metrics.transparent = backdrop_.transparent;
    metrics.backdrop_fallback = backdrop_.fallback;
    // The state Windows resolved, not the last request: an F11 handled elsewhere, a window menu
    // toggle or a snapped-away window all answer truthfully here.
    metrics.fullscreen = detail::win32_is_fullscreen(hwnd_);
    metrics.caption_region_count = caption_.count;
    metrics.caption_regions = caption_.regions;
    metrics.cursor = cursor_;
    // Display capabilities (docs/specs/os-events-v1.md section 4): the per-event monitor snapshot
    // (assumption flags set when the OS could not answer), not a topology query; DisplayAdded or
    // Removed tells the loop to re-read `displays()`. ClearType geometry is desktop-wide.
    detail::fill_win32_display_capabilities(hwnd_, metrics);
    return metrics;
}

double Win32Window::display_refresh_hz() const noexcept {
    // The query moved to window_display_win.cpp with the other display reads, so this file stays
    // inside its size budget.
    return detail::query_win32_display_refresh_hz(hwnd_);
}

// OS appearance preferences (issue #187): reduced motion plus `AppsUseLightTheme`; cheap reads,
// implemented in window_appearance_win.cpp.
AppearancePreference Win32Window::appearance() const noexcept {
    return detail::query_win32_appearance();
}

// Records one normalized event with its cause and per-window sequence (stale replays, section 3).
void Win32Window::enqueue(WindowEventType type, EventReason reason) {
    if (initializing_) {
        return;
    }
    WindowEvent event;
    event.type = type;
    event.metrics = metrics();
    event.reason = reason;
    event.sequence = sequence_.next();
    events_.push(event);
}

void Win32Window::request_close() {
    if (close_requested_) {
        return;
    }
    close_requested_ = true;
    close_delivered_ = false;
    enqueue(WindowEventType::Close);
}

void Win32Window::pump_messages() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != FALSE) {
        if (message.message == WM_QUIT) {
            // Thread shutdown has no HWND; surface it as the normalized shutdown event.
            request_close();
            continue;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

bool Win32Window::has_pending_events() const {
    return events_.count() > 0 || (close_requested_ && !close_delivered_) || input_.pending();
}

std::size_t Win32Window::poll_events(std::span<WindowEvent> events) {
    // Pump first, like X11: a poll-only caller (pump_once) otherwise goes "Not responding".
    if (GetCurrentThreadId() == owner_thread_) {
        pump_messages();
    }
    const std::size_t copied = events_.copy_to(events);
    for (std::size_t i = 0; i < copied; ++i) {
        if (events[i].type == WindowEventType::Close) {
            close_delivered_ = true;
        }
    }
    return copied;
}

bool Win32Window::wait_for_events(double timeout_seconds) {
    // The message queue belongs to the creating thread; a foreign-thread wait cannot observe it.
    if (GetCurrentThreadId() != owner_thread_) {
        return false;
    }
    const double timeout =
        std::isfinite(timeout_seconds) && timeout_seconds > 0.0 ? timeout_seconds : 0.0;
    const double deadline = steady_now_seconds() + timeout;

    for (;;) {
        pump_messages();
        if (has_pending_events()) {
            return true;
        }
        const double remaining = seconds_until(steady_now_seconds(), deadline);
        if (remaining <= 0.0) {
            return false;
        }
        const detail::ParkOutcome parked = parker_.park(remaining, wake_);
        if (parked == detail::ParkOutcome::Wake) {
            wake_->drain();
            pump_messages();
            return true; // A completion is queued: the loop drains it on this thread.
        }
        if (parked == detail::ParkOutcome::Failed) {
            // A broken message queue must not spin; idle out the remaining budget once.
            wait_until_seconds(deadline);
            return has_pending_events();
        }
        if (parked == detail::ParkOutcome::Timeout) {
            pump_messages();
            return has_pending_events();
        }
        // Otherwise input is available; loop to drain and re-check for events.
    }
}

void Win32Window::show() {
    if (hwnd_ != nullptr) {
        ShowWindow(hwnd_, SW_SHOW);
    }
}

void Win32Window::hide() {
    if (hwnd_ != nullptr) {
        ShowWindow(hwnd_, SW_HIDE);
    }
}

// One frame at the size the drag just produced: drains the Resize this message queued, lays out,
// paints and presents, so content follows the frame instead of being stretched by the compositor.
void Win32Window::run_live_frame() {
    if (!(in_size_move_ || in_nc_press_) || !live_frame_ || in_live_frame_) {
        return;
    }
    in_live_frame_ = true;
    live_frame_();
    in_live_frame_ = false;
}

void Win32Window::request_redraw() {
    if (hwnd_ != nullptr) {
        InvalidateRect(hwnd_, nullptr, FALSE); // coalesces repeated requests until WM_PAINT
    }
}

void Win32Window::close() {
    if (hwnd_ == nullptr || close_posted_) {
        return;
    }
    close_posted_ = true;
    PostMessageW(hwnd_, WM_CLOSE, 0, 0);
}

void Win32Window::set_fullscreen(bool fullscreen) {
    // A resize and a state change, reported once as Resize with the resolved metrics (WM_SIZE fires
    // too; one Resize keeps the engine's one repaint path).
    if (detail::win32_window_set_fullscreen(hwnd_, fullscreen_, fullscreen, owner_thread_)) {
        enqueue(WindowEventType::Resize,
                fullscreen ? EventReason::Fullscreen : EventReason::Restore);
    }
}

void Win32Window::set_caption_regions(std::span<const CaptionRegion> regions) {
    detail::win32_set_caption_regions(hwnd_, caption_, regions);
}

void Win32Window::set_cursor(CursorShape shape) {
    // Store first: the metrics answer it while the window is still being created and WM_SETCURSOR
    // reads it. A repeated shape still re-applies (another client may have reset the cursor).
    cursor_ = shape;
    detail::win32_apply_cursor(hwnd_, shape);
}

LRESULT Win32Window::handle_message(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    LRESULT input_result = 0;
    if (!initializing_ && input_.handle(window, message, wparam, lparam, input_result)) {
        return input_result;
    }
    switch (message) {
    // The custom title bar's non-client contract is one forwarding call (issue #232,
    // window-chrome-v1.md section 8.1); false leaves the message to DefWindowProcW.
    case WM_NCCALCSIZE:
    case WM_NCHITTEST:
    case WM_NCLBUTTONDOWN: {
        LRESULT answer = 0;
        if (detail::win32_custom_caption_message(window, caption_, message, wparam, lparam,
                                                 static_cast<int>(detail::win32_window_dpi(window)),
                                                 answer)) {
            return answer;
        }
        if (message == WM_NCLBUTTONDOWN && live_frame_ && is_move_or_size_press(wparam)) {
            // DefWindowProc runs a loop of its own from the press until the button comes up, and
            // WM_ENTERSIZEMOVE only arrives once the pointer has moved. Without a timer from the
            // press, a held button freezes every animation until the drag starts.
            in_nc_press_ = true;
            detail::win32_live_frame_timer(window, true);
            const LRESULT result = DefWindowProcW(window, message, wparam, lparam);
            in_nc_press_ = false;
            if (!in_size_move_) {
                detail::win32_live_frame_timer(window, false);
            }
            return result;
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }
    case WM_SIZE: {
        if (wparam == SIZE_MINIMIZED) {
            if (!minimized_) {
                minimized_ = true;
                enqueue(WindowEventType::Minimized, EventReason::Minimize);
            }
            return 0;
        }
        if (minimized_) {
            minimized_ = false;
            enqueue(WindowEventType::Restored, EventReason::Restore);
        }
        if (!applying_dpi_rect_) {
            // SIZE_MAXIMIZED/SIZE_RESTORED identify the window-manager state change; a plain size
            // change is the user or the system moving the frame.
            enqueue(WindowEventType::Resize,
                    wparam == SIZE_MAXIMIZED ? EventReason::Maximize : EventReason::User);
            run_live_frame();
        }
        return 0;
    }
    case WM_ENTERSIZEMOVE:
        in_size_move_ = true;
        detail::win32_live_frame_timer(window, true);
        return DefWindowProcW(window, message, wparam, lparam);
    case WM_EXITSIZEMOVE:
        in_size_move_ = false;
        detail::win32_live_frame_timer(window, false);
        // The drag may end on a size no live frame presented: one Resize repaints the final size.
        enqueue(WindowEventType::Resize, EventReason::User);
        return DefWindowProcW(window, message, wparam, lparam);
    case WM_TIMER:
        if (!detail::win32_is_live_frame_timer(wparam)) {
            return DefWindowProcW(window, message, wparam, lparam);
        }
        run_live_frame();
        return 0;
    case WM_DPICHANGED: {
        const auto* suggested = reinterpret_cast<const RECT*>(lparam);
        if (suggested != nullptr) {
            applying_dpi_rect_ = true;
            SetWindowPos(window, nullptr, suggested->left, suggested->top,
                         static_cast<int>(suggested->right - suggested->left),
                         static_cast<int>(suggested->bottom - suggested->top),
                         SWP_NOZORDER | SWP_NOACTIVATE);
            applying_dpi_rect_ = false;
        }
        enqueue(WindowEventType::DpiChange, EventReason::Dpi);
        return 0;
    }
    case WM_SETFOCUS:
        focused_ = true;
        enqueue(WindowEventType::Focus);
        return 0;
    case WM_KILLFOCUS:
        focused_ = false;
        enqueue(WindowEventType::Blur);
        return 0;
    case WM_SETTINGCHANGE:
    // Display capabilities (docs/specs/os-events-v1.md section 4): resolution/mode changes, DPI
    // changes, work-area moves and monitor hotplug all invalidate the window's display snapshot.
    // The message is recorded, never acted on: the loop re-queries the metrics at a tick boundary.
    case WM_DISPLAYCHANGE:
    case WM_DEVICECHANGE: {
        const detail::DisplayMessage classified =
            detail::classify_win32_display_message(message, wparam, lparam);
        if (!classified.handled) {
            return DefWindowProcW(window, message, wparam, lparam);
        }
        enqueue(classified.event, classified.reason);
        // A settings broadcast still belongs to DefWindowProc (other parameters of it are not
        // ours); a display change is fully recorded here.
        return classified.forward ? DefWindowProcW(window, message, wparam, lparam) : 0;
    }
    case WM_SETCURSOR: {
        // Pointer shape (issue #191): Windows re-asserts the cursor here, so this is where the
        // requested shape is installed. Only a client-area hit is ours; the frame keeps its own
        // arrows through DefWindowProcW.
        const auto answered = detail::win32_cursor_message(message, wparam, lparam, cursor_);
        if (answered.has_value()) {
            return *answered;
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }
    case WM_CLOSE:
        // Graceful shutdown is a normalized event; the owner destroys the window.
        request_close();
        return 0;
    case WM_GETOBJECT: {
        // UIA asks for the root provider: a pointer the bridge thread published earlier (the window
        // thread never waits on COM). With no root ready DefWindowProc keeps the default MSAA
        // bridge.
        const auto answered = detail::answer_accessibility_get_object(
            window, static_cast<std::uintptr_t>(wparam), static_cast<std::intptr_t>(lparam),
            accessibility_root_);
        if (answered.has_value()) {
            return static_cast<LRESULT>(*answered);
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }
    case WM_SHOWWINDOW:
        if (wparam == FALSE) {
            focused_ = false;
        } else if (!initializing_) {
            InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
    case WM_NCDESTROY:
        // The hook must not survive the window: its context may already be gone.
        accessibility_root_ = {};
        hwnd_ = nullptr;
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        return DefWindowProcW(window, message, wparam, lparam);
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

} // namespace

bool Window::wait_for_events(double timeout_seconds) {
    // Default for platform windows without an OS event source: idle for the bounded timeout and
    // report no event so a polling caller still throttles instead of spinning.
    if (std::isfinite(timeout_seconds) && timeout_seconds > 0.0) {
        wait_until_seconds(steady_now_seconds() + timeout_seconds);
    }
    return false;
}

std::unique_ptr<Window> create_window(const WindowDesc& desc) {
    auto window = std::make_unique<Win32Window>();
    if (!window->create(desc)) {
        return nullptr;
    }
    return window;
}

} // namespace tessera::hal
