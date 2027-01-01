// SPDX-License-Identifier: MIT

#include "tessera/appfw/notification_win32.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
// shellapi.h needs windows.h first, so include sorting stays off for the pair.
// clang-format off
#include <windows.h>
#include <shellapi.h>
// clang-format on

#include <algorithm>
#include <cwchar>
#include <deque>
#include <iterator>
#include <utility>

namespace tessera::appfw {
namespace {

// The shell's field sizes in UTF-16 units, without the terminator.
constexpr std::size_t kTooltipUnits = 127;
constexpr std::size_t kTitleUnits = 63;
constexpr std::size_t kBodyUnits = 255;
constexpr UINT kIconId = 1;
constexpr UINT kCallbackMessage = WM_APP + 1;
constexpr wchar_t kWindowClass[] = L"TesseraNotification";

std::wstring widen(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    const int length = static_cast<int>(std::min<std::size_t>(text.size(), 4096));
    const int units = MultiByteToWideChar(CP_UTF8, 0, text.data(), length, nullptr, 0);
    std::wstring out(static_cast<std::size_t>(std::max(units, 0)), L'\0');
    if (units > 0) {
        (void)MultiByteToWideChar(CP_UTF8, 0, text.data(), length, out.data(), units);
    }
    return out;
}

// Copies into a fixed shell field, never splitting a surrogate pair.
template<std::size_t N> void copy_field(wchar_t (&field)[N], std::string_view text) {
    const std::wstring wide = widen(text);
    std::size_t units = std::min(wide.size(), N - 1);
    if (units > 0 && units < wide.size() && IS_HIGH_SURROGATE(wide[units - 1])) {
        --units;
    }
    std::copy_n(wide.data(), units, field);
    field[units] = L'\0';
}

// Cuts UTF-8 to at most `max_units` UTF-16 units, on a character boundary.
std::string cut(std::string_view text, std::size_t max_units) {
    std::size_t units = 0;
    std::size_t at = 0;
    while (at < text.size()) {
        const auto lead = static_cast<unsigned char>(text[at]);
        const std::size_t length = lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
        const std::size_t needed = length == 4 ? 2 : 1;
        if (units + needed > max_units || at + length > text.size()) {
            break;
        }
        units += needed;
        at += length;
    }
    return std::string(text.substr(0, at));
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == kCallbackMessage) {
        auto* backend =
            reinterpret_cast<Win32NotificationBackend*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        const UINT event = LOWORD(lparam);
        if (backend != nullptr && event == NIN_BALLOONUSERCLICK) {
            backend->on_tray_event(TrayEvent::Clicked);
        } else if (backend != nullptr && event == NIN_BALLOONTIMEOUT) {
            backend->on_tray_event(TrayEvent::TimedOut);
        }
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

// A top-level window that is never shown.
HWND create_callback_window(Win32NotificationBackend* backend) {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.lpszClassName = kWindowClass;
    (void)RegisterClassExW(&window_class); // already registered is fine
    const HWND window = CreateWindowExW(0, kWindowClass, L"", WS_OVERLAPPED, 0, 0, 0, 0, nullptr,
                                        nullptr, instance, nullptr);
    if (window != nullptr) {
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(backend));
    }
    return window;
}

bool call_shell(HWND window, const TrayCommand& command) {
    if (window == nullptr) {
        return false;
    }
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = window;
    data.uID = kIconId;
    switch (command.operation) {
    case TrayOperation::Add:
        data.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_SHOWTIP;
        data.uCallbackMessage = kCallbackMessage;
        // The stock application icon; `IDI_APPLICATION` is the narrow form without `UNICODE`.
        data.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
        copy_field(data.szTip, command.tooltip);
        if (Shell_NotifyIconW(NIM_ADD, &data) == FALSE) {
            return false;
        }
        // Version 4 reports the balloon events in the low word of lparam.
        data.uVersion = NOTIFYICON_VERSION_4;
        (void)Shell_NotifyIconW(NIM_SETVERSION, &data);
        return true;
    case TrayOperation::Show:
    case TrayOperation::Hide:
        data.uFlags = NIF_INFO;
        // An empty body removes the balloon.
        copy_field(data.szInfoTitle, command.title);
        copy_field(data.szInfo, command.body);
        data.dwInfoFlags = NIIF_INFO | (command.silent ? NIIF_NOSOUND : 0U);
        return Shell_NotifyIconW(NIM_MODIFY, &data) != FALSE;
    case TrayOperation::Remove:
        return Shell_NotifyIconW(NIM_DELETE, &data) != FALSE;
    }
    return false;
}

} // namespace

struct Win32NotificationBackend::Impl {
    Win32NotificationConfig config;
    HWND window = nullptr;
    bool icon_added = false;
    // The shown notification; empty id for none.
    std::string id;
    std::string link;
    std::deque<NotificationActivation> activations;

    bool send(const TrayCommand& command) {
        return config.shell ? config.shell(command) : call_shell(window, command);
    }

    bool add_icon() {
        TrayCommand command;
        command.operation = TrayOperation::Add;
        command.tooltip = cut(config.app_name, kTooltipUnits);
        icon_added = send(command);
        return icon_added;
    }

    bool show(const NotificationRequest& request) {
        TrayCommand command;
        command.operation = TrayOperation::Show;
        // A balloon needs a body, so a lone title becomes the body under the app's name.
        const bool title_only = request.body.empty();
        command.title =
            cut(title_only || request.title.empty() ? config.app_name : request.title, kTitleUnits);
        command.body = cut(title_only ? request.title : request.body, kBodyUnits);
        command.silent =
            std::ranges::any_of(config.channels, [&](const NotificationChannel& channel) {
                return channel.silent && channel.id == request.channel;
            });
        return send(command);
    }

    void hide() {
        id.clear();
        link.clear();
        if (icon_added) {
            TrayCommand command;
            command.operation = TrayOperation::Hide;
            (void)send(command);
        }
    }
};

Win32NotificationBackend::Win32NotificationBackend(Win32NotificationConfig config)
    : impl_(std::make_unique<Impl>()) {
    impl_->config = std::move(config);
    if (!impl_->config.shell) {
        impl_->window = create_callback_window(this);
    }
}

Win32NotificationBackend::~Win32NotificationBackend() {
    if (impl_->icon_added) {
        TrayCommand command;
        command.operation = TrayOperation::Remove;
        (void)impl_->send(command);
    }
    if (impl_->window != nullptr) {
        SetWindowLongPtrW(impl_->window, GWLP_USERDATA, 0);
        DestroyWindow(impl_->window);
    }
}

NotificationBackendCapabilities Win32NotificationBackend::capabilities() const {
    NotificationBackendCapabilities capabilities;
    capabilities.scheduling = false;
    capabilities.actions = false;
    capabilities.badge = false;
    capabilities.push = false;
    return capabilities;
}

bool Win32NotificationBackend::post(const NotificationRequest& request) {
    if (request.deliver_at_ms != 0 || !request.actions.empty() ||
        (request.title.empty() && request.body.empty())) {
        return false;
    }
    // A restarted Explorer forgets the icon: add it again once when showing fails.
    const bool added_now = !impl_->icon_added;
    if (added_now && !impl_->add_icon()) {
        return false;
    }
    if (!impl_->show(request) && (added_now || !impl_->add_icon() || !impl_->show(request))) {
        return false;
    }
    impl_->id = request.id;
    impl_->link = request.link;
    return true;
}

bool Win32NotificationBackend::cancel(std::string_view id) {
    if (impl_->id.empty() || impl_->id != id) {
        return false;
    }
    impl_->hide();
    return true;
}

void Win32NotificationBackend::cancel_all() {
    impl_->activations.clear();
    impl_->hide();
}

bool Win32NotificationBackend::set_badge(std::uint32_t) {
    return false;
}

void Win32NotificationBackend::on_tray_event(TrayEvent event) {
    // A timeout may belong to the balloon a newer one replaced, so only a click acts.
    if (event != TrayEvent::Clicked || impl_->id.empty() || impl_->config.max_activations == 0) {
        return;
    }
    if (impl_->activations.size() >= impl_->config.max_activations) {
        impl_->activations.pop_front();
    }
    NotificationActivation activation;
    activation.notification_id = std::exchange(impl_->id, {});
    activation.link = std::exchange(impl_->link, {});
    impl_->activations.push_back(std::move(activation));
    if (impl_->config.wake) {
        impl_->config.wake();
    }
}

std::size_t
Win32NotificationBackend::drain(const std::function<void(NotificationActivation)>& sink) {
    std::deque<NotificationActivation> taps;
    taps.swap(impl_->activations);
    for (NotificationActivation& activation : taps) {
        sink(std::move(activation));
    }
    return taps.size();
}

} // namespace tessera::appfw
