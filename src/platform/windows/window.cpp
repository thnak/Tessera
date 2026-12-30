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
#include "win32_connection.hpp"
#include "win32_file_drop.hpp"
#include "win32_input.hpp"
#include "win32_text_input.hpp"
#include "win32_window.hpp"
#include "window_accessibility_win.hpp"
#include "window_backdrop.hpp"
#include "window_caption_win.hpp"
#include "window_chrome_win.hpp"
#include "window_cursor_win.hpp"
#include "window_display_win.hpp"
#include "window_event_queue.hpp"
#include "window_fullscreen_win.hpp"
#include "window_guard_win.hpp"
#include "window_live_frame_win.hpp"
#include "window_state_win.hpp"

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

using detail::EventQueue;

class Win32Window final : public Window, public detail::Win32Peer {
public:
    explicit Win32Window(detail::Win32Connection& connection)
        : connection_(&connection) {}

    ~Win32Window() override;

    Win32Window(const Win32Window&) = delete;
    Win32Window& operator=(const Win32Window&) = delete;

    bool create(const WindowDesc& desc);

    [[nodiscard]] WindowMetrics metrics() const override;
    [[nodiscard]] WindowSystem window_system() const noexcept override {
        return WindowSystem::Win32;
    }
    [[nodiscard]] NativeWindowHandle native_handle() const override {
        return {nullptr, hwnd_};
    }
    [[nodiscard]] AccessibilityHostHandle accessibility_host_handle() const override {
        return {hwnd_};
    }
    std::size_t poll_events(std::span<WindowEvent> events) override;
    LRESULT win32_handle_message(HWND window, UINT message, WPARAM wparam, LPARAM lparam) override {
        return handle_message(window, message, wparam, lparam);
    }
    // The raw filter (issue #1849) sees the WndProc message before Tessera. The MSG handed over
    // carries hwnd/message/wParam/lParam; time and pt are not available inside WndProc.
    bool win32_raw_filter(HWND window, UINT message, WPARAM wparam, LPARAM lparam) override {
        if (raw_filter_ == nullptr) {
            return false;
        }
        MSG native{};
        native.hwnd = window;
        native.message = message;
        native.wParam = wparam;
        native.lParam = lparam;
        const RawOsEvent raw{WindowSystem::Win32, static_cast<std::uint32_t>(message), &native};
        return raw_filter_(raw_filter_user_, raw);
    }
    void set_raw_event_filter(RawEventFilter filter, void* user = nullptr) override {
        raw_filter_ = filter;
        raw_filter_user_ = user;
    }
    [[nodiscard]] bool supports_raw_event_filter() const noexcept override {
        return true;
    }
    [[nodiscard]] bool win32_has_pending_events() const override {
        // The wait predicate: normalized events, an undelivered close and translated input all
        // end the platform wait instead of sleeping.
        return events_.count() > 0 || (close_requested_ && !close_delivered_) || input_.pending();
    }
    void win32_request_close() override {
        request_close();
    }
    void show() override;
    void hide() override;
    void request_redraw() override;
    void close() override;
    void set_fullscreen(bool fullscreen) override;
    void set_title(std::string_view title) override {
        detail::win32_set_title(hwnd_, owner_thread_, title);
    }
    [[nodiscard]] bool supports_fullscreen() const noexcept override {
        return true;
    }
    void set_caption_regions(std::span<const CaptionRegion> regions) override;
    ChromeResult apply_chrome(const ChromeRequest& request) override {
        return detail::win32_apply_chrome(hwnd_, request);
    }
    void perform_caption_action(CaptionRegionKind kind) override {
        detail::win32_perform_caption_button(hwnd_, kind);
    }
    // Pointer shape (issue #191, window-chrome-v1.md section 8.5); WM_SETCURSOR re-installs it.
    void set_cursor(CursorShape shape) override;
    [[nodiscard]] bool supports_cursor() const noexcept override {
        return true;
    }
    void set_input_queue(ui::InputQueue* queue) override {
        input_.set_queue(queue);
        file_drop_.set_queue(queue);
    }
    // Text input (issue #1894): the focused field's TSF document, IMM32 as the fallback.
    void set_file_drop_enabled(bool enabled) override {
        if (GetCurrentThreadId() == owner_thread_) {
            file_drop_.set_enabled(hwnd_, enabled);
        }
    }
    [[nodiscard]] bool supports_file_drop() const noexcept override {
        return true;
    }
    void set_text_input_active(bool active) override {
        text_input_.set_active(active);
    }
    void set_text_input_surrounding(const TextInputSurrounding& surrounding) override {
        text_input_.set_surrounding(surrounding);
    }
    void set_text_input_rect(const TextInputRect& rect) override {
        text_input_.set_rect(rect);
    }
    void set_text_input_purpose(TextInputPurpose purpose) override {
        text_input_.set_purpose(purpose);
    }
    void set_accessibility_root(AccessibilityRoot root) override {
        accessibility_root_ = root;
    }
    void set_live_frame_callback(std::function<void()> callback) override {
        live_frame_ = std::move(callback);
    }

private:
    LRESULT handle_message(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    void enqueue(WindowEventType type, EventReason reason = EventReason::Unspecified);
    void request_close();
    void run_live_frame();

    detail::Win32Connection* connection_ = nullptr;
    bool peer_registered_ = false;
    HWND hwnd_ = nullptr;
    DWORD owner_thread_ = GetCurrentThreadId();
    // The app's raw event filter (issue #1849); null when none is installed.
    RawEventFilter raw_filter_ = nullptr;
    void* raw_filter_user_ = nullptr;
    EventQueue events_;
    Win32InputTranslator input_;
    detail::Win32TextInput text_input_;
    detail::Win32FileDrop file_drop_;
    AccessibilityRoot accessibility_root_{};
    bool focused_ = false;
    bool minimized_ = false;
    // Between WM_ENTERSIZEMOVE and WM_EXITSIZEMOVE the modal loop owns the thread, so `live_frame_`
    // renders from the size messages; `in_live_frame_` stops a pumped message re-entering it.
    bool in_size_move_ = false;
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

bool Win32Window::create(const WindowDesc& desc) {
    if (desc.width == 0 || desc.height == 0) {
        return false;
    }
    const UINT dpi = GetDpiForSystem();
    const DWORD style = WS_OVERLAPPEDWINDOW;
    const DWORD ex_style = 0;
    // The create-time outer rectangle comes from the display TU (with the other DPI arithmetic) so
    // WindowDesc stays logical pixels on whichever monitor the window lands on.
    const RECT rect = detail::win32_outer_rect_for_logical(desc.width, desc.height, dpi, style);

    const std::wstring title = detail::win32_widen(desc.title);
    // Before the window exists, so WM_NCCALCSIZE already answers "no frame" for the first message.
    caption_.requested = desc.custom_title_bar;
    hwnd_ = CreateWindowExW(ex_style, detail::kWin32WindowClassName,
                            title.empty() ? L"Tessera" : title.c_str(), style, CW_USEDEFAULT,
                            CW_USEDEFAULT, static_cast<int>(rect.right - rect.left),
                            static_cast<int>(rect.bottom - rect.top), nullptr, nullptr,
                            GetModuleHandleW(nullptr), static_cast<detail::Win32Peer*>(this));
    if (hwnd_ == nullptr) {
        return false;
    }
    if (connection_ != nullptr) {
        connection_->add_peer(this);
        peer_registered_ = true;
    }
    text_input_.attach(hwnd_, input_);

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
    if (caption_.requested) {
        detail::win32_install_custom_frame(hwnd_, backdrop_.transparent);
    }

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
    if (peer_registered_ && connection_ != nullptr) {
        connection_->remove_peer(this);
        peer_registered_ = false;
    }
    if (hwnd_ == nullptr) {
        return;
    }
    // DestroyWindow is only valid on the owning thread. A foreign-thread destructor detaches and
    // leaks the OS window rather than racing the owning thread's message loop.
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    if (GetCurrentThreadId() == owner_thread_) {
        text_input_.detach(input_);
        file_drop_.detach();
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
    if (!detail::fill_win32_window_state(hwnd_, metrics)) {
        return metrics;
    }
    metrics.focused = focused_;
    metrics.backdrop = backdrop_.material;
    metrics.transparent = backdrop_.transparent;
    metrics.backdrop_fallback = backdrop_.fallback;
    metrics.caption_hot = caption_.hot;
    metrics.caption_region_count = caption_.count;
    metrics.caption_regions = caption_.regions;
    metrics.cursor = cursor_;
    return metrics;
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

std::size_t Win32Window::poll_events(std::span<WindowEvent> events) {
    // Pump first, like X11: a poll-only caller (pump_once) otherwise goes "Not responding". The
    // platform owns the message pump; a window outside a platform (a null connection) still
    // answers its own queue.
    if (GetCurrentThreadId() == owner_thread_ && connection_ != nullptr) {
        connection_->pump_events();
    }
    const std::size_t copied = events_.copy_to(events);
    for (std::size_t i = 0; i < copied; ++i) {
        if (events[i].type == WindowEventType::Close) {
            close_delivered_ = true;
        }
    }
    return copied;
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
    if (!in_size_move_ || !live_frame_ || in_live_frame_) {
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
    // CreateWindowExW delivers WM_NCCREATE before it returns the handle; record it so handlers
    // during creation observe the same `hwnd_` the old per-window procedure did.
    if (message == WM_NCCREATE) {
        hwnd_ = window;
    }
    LRESULT input_result = 0;
    if (!initializing_ && input_.handle(window, message, wparam, lparam, input_result)) {
        return input_result;
    }
    switch (message) {
    // The custom title bar's non-client contract is one forwarding call (issue #232,
    // window-chrome-v1.md section 8.1); false leaves the message to DefWindowProcW.
    case WM_NCCALCSIZE:
    case WM_NCHITTEST:
    case WM_NCLBUTTONDOWN:
    case WM_NCMOUSEMOVE:
    case WM_NCMOUSELEAVE: {
        LRESULT answer = 0;
        bool hot_changed = false;
        if (detail::win32_custom_caption_message(window, caption_, message, wparam, lparam,
                                                 static_cast<int>(detail::win32_window_dpi(window)),
                                                 answer, hot_changed)) {
            return answer;
        }
        if (hot_changed) {
            enqueue(WindowEventType::Resize, EventReason::User); // repaints the hot button
        }
        return detail::win32_def_proc_live(window, message, wparam, lparam, in_size_move_);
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
        // A settings broadcast still belongs to DefWindowProc; a display change is recorded here.
        return classified.forward ? DefWindowProcW(window, message, wparam, lparam) : 0;
    }
    case WM_SETCURSOR: {
        // Pointer shape (issue #191): Windows re-asserts the cursor here, so the requested shape is
        // installed here. Only a client-area hit is ours; the frame keeps its arrows.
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
        // UIA asks for the root provider the bridge thread published earlier (no COM wait here);
        // with none ready DefWindowProc keeps the default MSAA bridge.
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
        file_drop_.detach();
        hwnd_ = nullptr;
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        return DefWindowProcW(window, message, wparam, lparam);
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

} // namespace

namespace detail {

std::unique_ptr<Window> create_win32_window(Win32Connection& connection, const WindowDesc& desc) {
    auto window = std::make_unique<Win32Window>(connection);
    if (!window->create(desc)) {
        return nullptr;
    }
    return window;
}

} // namespace detail

} // namespace tessera::hal
