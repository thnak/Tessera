// SPDX-License-Identifier: MIT

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "tessera/hal/platform.hpp"
#include "tessera/hal/window.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

// `dbt.h` (the device-broadcast constants this test posts) needs `windows.h` first and must not be
// re-sorted ahead of it; same order as src/platform/windows/window_display_win.hpp.
// clang-format off
#include <windows.h>
#include <dbt.h>
// clang-format on

namespace {

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "window_win32: " << message << "\n";
    }
    return condition;
}

bool approx(float value, float expected, float tolerance = 1.0f) {
    return value >= expected - tolerance && value <= expected + tolerance;
}

HWND find_system_window() {
    HWND found = nullptr;
    EnumWindows(
        [](HWND window, LPARAM out) -> BOOL {
            wchar_t title[64]{};
            DWORD owner = 0;
            GetWindowThreadProcessId(window, &owner);
            if (owner == GetCurrentProcessId() && GetWindowTextW(window, title, 64) > 0 &&
                std::wstring_view(title) == L"Tessera.Hal.SystemEvents") {
                *reinterpret_cast<HWND*>(out) = window;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&found));
    return found;
}

void pump_messages(tessera::hal::Platform& platform) {
    (void)platform.pump(0.0);
}

// The raw per-window filter (issue #1849): records what it saw and consumes WM_CLOSE.
struct RawFilterRecord {
    int seen = 0;
    bool saw_close = false;
};

bool consume_close(void* user, const tessera::hal::RawOsEvent& raw) {
    auto* record = static_cast<RawFilterRecord*>(user);
    ++record->seen;
    if (raw.system == tessera::hal::WindowSystem::Win32 && raw.type == WM_CLOSE) {
        record->saw_close = true;
        return true;
    }
    return false;
}

HWND find_window(std::string_view title) {
    return FindWindowA(nullptr, std::string(title).c_str());
}

// Sets the outer window size so the client area becomes `client_width` x `client_height` physical
// pixels at the window's current DPI.
bool resize_client(HWND window, std::uint32_t client_width, std::uint32_t client_height) {
    const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_STYLE));
    const DWORD ex_style = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_EXSTYLE));
    RECT rect{0, 0, static_cast<LONG>(client_width), static_cast<LONG>(client_height)};
    if (AdjustWindowRectExForDpi(&rect, style, FALSE, ex_style, GetDpiForWindow(window)) == FALSE) {
        return false;
    }
    return SetWindowPos(window, nullptr, 0, 0, static_cast<int>(rect.right - rect.left),
                        static_cast<int>(rect.bottom - rect.top),
                        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER) != FALSE;
}

bool contains_event(const std::array<tessera::hal::WindowEvent, 32>& events, std::size_t count,
                    tessera::hal::WindowEventType type,
                    const tessera::hal::WindowEvent** found = nullptr) {
    for (std::size_t i = 0; i < count; ++i) {
        if (events[i].type == type) {
            if (found != nullptr) {
                *found = &events[i];
            }
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    using tessera::hal::WindowEvent;
    using tessera::hal::WindowEventType;
    using tessera::hal::WindowMetrics;

    const std::string title = "Tessera Win32 window test " + std::to_string(GetCurrentProcessId());

    tessera::hal::WindowDesc desc;
    desc.title = title;
    desc.width = 320;
    desc.height = 200;
    desc.visible = false;

    auto platform = tessera::hal::create_platform(tessera::hal::PlatformDesc{});
    if (!expect(platform != nullptr, "create_platform returns a Win32 platform")) {
        return 1;
    }

    // ADR-142 landing 4: the process-level system window receives display configuration and
    // appearance notifications into the platform's SystemEvent queue, and injection shares the
    // same ordered/coalesced ring.
    {
        // EnumWindows lists only top-level windows, which are what a broadcast reaches.
        const HWND system_hwnd = find_system_window();
        if (!expect(system_hwnd != nullptr && IsWindowVisible(system_hwnd) == FALSE,
                    "the hidden top-level system window exists")) {
            return 44;
        }
        std::array<tessera::hal::SystemEvent, 8> system_events{};
        if (!expect(platform->poll_system_events(system_events) == 0,
                    "a fresh platform has no system events")) {
            return 45;
        }
        SendMessageW(system_hwnd, WM_CLOSE, 0, 0);
        if (!expect(IsWindow(system_hwnd) != FALSE, "an external close keeps the system window")) {
            return 90;
        }
        SendMessageW(system_hwnd, WM_DEVICECHANGE, DBT_DEVNODES_CHANGED, 0);
        pump_messages(*platform);
        if (!expect(platform->poll_system_events(system_events) == 0,
                    "a device-tree change is not a display event")) {
            return 92;
        }
        static constexpr wchar_t kEnvironment[] = L"Environment";
        SendMessageW(system_hwnd, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(kEnvironment));
        pump_messages(*platform);
        if (!expect(platform->poll_system_events(system_events) == 1 &&
                        system_events[0].type == tessera::hal::OsEventType::EnvironmentChanged,
                    "the environment broadcast becomes EnvironmentChanged")) {
            return 91;
        }
        PostMessageW(system_hwnd, WM_DISPLAYCHANGE, 0, 0);
        pump_messages(*platform);
        std::size_t count = platform->poll_system_events(system_events);
        if (!expect(count == 1 &&
                        system_events[0].type == tessera::hal::OsEventType::DisplayChanged &&
                        system_events[0].reason == tessera::hal::EventReason::Display,
                    "WM_DISPLAYCHANGE through the system window is a DisplayChanged system "
                    "event")) {
            return 46;
        }
        static constexpr wchar_t kImmersiveColorSet[] = L"ImmersiveColorSet";
        // Sent, not posted: Windows refuses to post a message that carries a pointer.
        SendMessageW(system_hwnd, WM_SETTINGCHANGE, 0,
                     reinterpret_cast<LPARAM>(kImmersiveColorSet));
        pump_messages(*platform);
        count = platform->poll_system_events(system_events);
        if (!expect(count == 1 &&
                        system_events[0].type == tessera::hal::OsEventType::ThemeChanged &&
                        system_events[0].reason == tessera::hal::EventReason::System,
                    "the immersive color set becomes ThemeChanged")) {
            return 47;
        }
        SendMessageW(system_hwnd, WM_SETTINGCHANGE, SPI_SETCLIENTAREAANIMATION, 0);
        pump_messages(*platform);
        count = platform->poll_system_events(system_events);
        if (!expect(count == 1 &&
                        system_events[0].type == tessera::hal::OsEventType::ReducedMotionChanged,
                    "the animation setting becomes ReducedMotionChanged")) {
            return 48;
        }
        // Sent as well: a device event with bit 0x8000 counts as carrying a pointer.
        SendMessageW(system_hwnd, WM_DEVICECHANGE, DBT_DEVICEARRIVAL, 0);
        pump_messages(*platform);
        count = platform->poll_system_events(system_events);
        if (!expect(count == 1 &&
                        system_events[0].type == tessera::hal::OsEventType::DisplayAdded &&
                        system_events[0].reason == tessera::hal::EventReason::Hotplug,
                    "a monitor arrival becomes DisplayAdded")) {
            return 49;
        }
        tessera::hal::SystemEvent injected;
        injected.type = tessera::hal::OsEventType::Suspend;
        if (!expect(platform->inject_system_event(injected), "inject accepts a system event")) {
            return 50;
        }
        pump_messages(*platform);
        count = platform->poll_system_events(system_events);
        if (!expect(count == 1 && system_events[0].type == tessera::hal::OsEventType::Suspend,
                    "an injected system event arrives at the tick boundary")) {
            return 51;
        }
    }

    auto window = platform->create_window(desc);
    if (!expect(window != nullptr, "create_window returns a window")) {
        return 1;
    }

    const HWND hwnd = find_window(title);
    if (!expect(hwnd != nullptr, "native window exists")) {
        return 2;
    }

    const WindowMetrics initial = window->metrics();
    if (!expect(initial.physical_width > 0 && initial.physical_height > 0,
                "initial physical size is non-zero") ||
        !expect(approx(static_cast<float>(initial.logical_width), 320.0f),
                "initial logical width follows WindowDesc") ||
        !expect(approx(static_cast<float>(initial.logical_height), 200.0f),
                "initial logical height follows WindowDesc") ||
        !expect(initial.dpi_scale > 0.0f, "initial dpi scale is positive") ||
        !expect(!initial.minimized, "hidden window is not minimized")) {
        return 3;
    }

    std::array<WindowEvent, 32> events{};
    if (!expect(window->poll_events(events) == 0, "creation records no events")) {
        return 4;
    }

    // The display-refresh query is a per-monitor OS read: it reports either a real rate inside the
    // documented sane bounds or the documented "unknown" value (a virtual/RDP session may show no
    // mode), never a throw and never a guessed rate. The platform topology is the source.
    std::array<tessera::hal::DisplayInfo, tessera::hal::kMaxDisplays> displays{};
    const std::size_t display_count = platform->displays(displays);
    const tessera::hal::DisplayInfo* active = tessera::hal::find_display(
        std::span<const tessera::hal::DisplayInfo>(displays.data(), display_count),
        initial.display);
    const double refresh_hz = active != nullptr && !active->refresh_hz_assumed
                                  ? static_cast<double>(active->refresh_hz)
                                  : tessera::hal::kUnknownRefreshHz;
    if (!expect(refresh_hz == tessera::hal::kUnknownRefreshHz ||
                    (refresh_hz >= tessera::hal::kMinDisplayRefreshHz &&
                     refresh_hz <= tessera::hal::kMaxDisplayRefreshHz),
                "display refresh is unknown or a sane rate")) {
        return 12;
    }
    std::cout << "window_win32: display refresh " << refresh_hz << " Hz\n";

    // Resizing the hidden window must produce one coalesced Resize carrying the new metrics.
    if (!expect(resize_client(hwnd, 480, 320), "SetWindowPos resize succeeds")) {
        return 5;
    }
    pump_messages(*platform);

    const std::size_t resize_count = window->poll_events(events);
    const WindowEvent* resize_event = nullptr;
    if (!expect(contains_event(events, resize_count, WindowEventType::Resize, &resize_event),
                "resize produces a Resize event")) {
        return 6;
    }
    const WindowMetrics resized = window->metrics();
    if (!expect(resized.physical_width == 480 && resized.physical_height == 320,
                "metrics follow the new client size") ||
        !expect(resize_event->metrics.physical_width == resized.physical_width &&
                    resize_event->metrics.physical_height == resized.physical_height,
                "Resize event carries current metrics") ||
        !expect(approx(resized.dpi_scale, initial.dpi_scale), "resize keeps the dpi scale")) {
        return 7;
    }

    // Requesting a redraw is coalesced by InvalidateRect and must not emit a normalized event.
    window->request_redraw();
    window->request_redraw();
    pump_messages(*platform);
    if (!expect(window->poll_events(events) == 0, "redraw requests emit no window events")) {
        return 8;
    }

    // Full-screen round trip (#232): entering covers the monitor and reports the mode, leaving
    // restores the client size the window had. A real window manager/compositor is not needed: the
    // backend itself applies and reverts its own placement.
    {
        if (!expect(window->supports_fullscreen(), "the Win32 backend supports full-screen")) {
            return 13;
        }
        const WindowMetrics before = window->metrics();
        window->set_fullscreen(true);
        pump_messages(*platform);
        (void)window->poll_events(events);
        const WindowMetrics full = window->metrics();
        if (!expect(full.fullscreen, "entering reports the full-screen mode") ||
            !expect(full.physical_width >= before.physical_width,
                    "the full-screen client area is at least the windowed one") ||
            !expect(full.logical_width >= before.logical_width,
                    "the full-screen logical width is at least the windowed one")) {
            return 14;
        }
        window->set_fullscreen(false);
        pump_messages(*platform);
        (void)window->poll_events(events);
        const WindowMetrics restored = window->metrics();
        if (!expect(!restored.fullscreen, "leaving reports the windowed mode again") ||
            !expect(restored.physical_width == before.physical_width,
                    "leaving restores the pre-full-screen client width") ||
            !expect(restored.physical_height == before.physical_height,
                    "leaving restores the pre-full-screen client height")) {
            return 15;
        }
        // A repeated request is harmless and leaves the mode as it was.
        window->set_fullscreen(true);
        window->set_fullscreen(true);
        pump_messages(*platform);
        (void)window->poll_events(events);
        if (!expect(window->metrics().fullscreen, "a repeated enter stays full-screen")) {
            return 16;
        }
        window->set_fullscreen(false);
        pump_messages(*platform);
        (void)window->poll_events(events);
    }

    // Caption regions (#232, window-chrome-v1.md section 8.1): publishing them is reported through
    // the metrics, and an empty list returns the window to the system-frame answer.
    {
        const std::array<tessera::hal::CaptionRegion, 2> regions{
            tessera::hal::CaptionRegion{tessera::hal::WindowRect{0, 0, 32, 32},
                                        tessera::hal::CaptionRegionKind::SystemMenu},
            tessera::hal::CaptionRegion{tessera::hal::WindowRect{260, 0, 46, 32},
                                        tessera::hal::CaptionRegionKind::Close},
        };
        window->set_caption_regions(regions);
        pump_messages(*platform);
        const WindowMetrics custom = window->metrics();
        if (!expect(custom.caption_region_count == 2, "the caption regions are published") ||
            !expect(custom.caption_regions[1].kind == tessera::hal::CaptionRegionKind::Close,
                    "the published kinds are kept")) {
            return 17;
        }
        window->set_caption_regions({});
        pump_messages(*platform);
        if (!expect(window->metrics().caption_region_count == 0,
                    "an empty list returns the window to the system frame")) {
            return 18;
        }
    }

    // Custom title bar (window-chrome-v1.md section 8.1): a window created with it answers
    // WM_NCCALCSIZE with "no frame" from the first message, before any region is published, while a
    // default window keeps its frame; the chrome request is accepted on the hidden window.
    {
        constexpr const char* kCustomTitle = "Tessera Window Chrome Test";
        tessera::hal::WindowDesc custom_desc;
        custom_desc.title = kCustomTitle;
        custom_desc.width = 320;
        custom_desc.height = 200;
        custom_desc.visible = false;
        custom_desc.custom_title_bar = true;
        auto custom_window = platform != nullptr ? platform->create_window(custom_desc) : nullptr;
        const HWND custom_hwnd = find_window(kCustomTitle);
        if (!expect(custom_window != nullptr && custom_hwnd != nullptr,
                    "a custom-title-bar window is created")) {
            return 40;
        }
        const auto client_after_nc_calc = [](HWND target) {
            RECT outer{};
            GetWindowRect(target, &outer);
            WINDOWPOS position{};
            NCCALCSIZE_PARAMS params{};
            params.rgrc[0] = outer;
            params.lppos = &position;
            SendMessageW(target, WM_NCCALCSIZE, TRUE, reinterpret_cast<LPARAM>(&params));
            return std::pair<RECT, RECT>(outer, params.rgrc[0]);
        };
        const auto [custom_outer, custom_client] = client_after_nc_calc(custom_hwnd);
        if (!expect(EqualRect(&custom_outer, &custom_client) != FALSE,
                    "a custom window has no non-client frame before any region is published")) {
            return 41;
        }
        const auto [system_outer, system_client] = client_after_nc_calc(hwnd);
        if (!expect(EqualRect(&system_outer, &system_client) == FALSE,
                    "a default window keeps its frame")) {
            return 42;
        }
        tessera::hal::ChromeRequest request;
        request.scheme = tessera::hal::ChromeScheme::Dark;
        request.background = {16, 16, 16};
        request.foreground = {240, 240, 240};
        request.custom_title_bar = true;
        if (!expect(custom_window->supports_custom_title_bar(), "Win32 supports the custom bar") ||
            !expect(custom_window->apply_chrome(request) != tessera::hal::ChromeResult::Skipped,
                    "the chrome request reaches DWM on a hidden window") ||
            !expect(!custom_window->metrics().maximized, "a new window is not maximized")) {
            return 43;
        }
    }

    // Pointer shape (#191, window-chrome-v1.md section 8.5): a real window reports the shape it
    // resolved, and returning to the default arrow is reported again. This drives the HAL path
    // (set_cursor -> SetCursor plus WM_SETCURSOR) without inspecting the OS cursor handle, which is
    // per-thread state a test cannot read back reliably.
    {
        if (!expect(window->supports_cursor(), "the Win32 backend supports pointer shapes")) {
            return 19;
        }
        if (!expect(window->metrics().cursor == tessera::hal::CursorShape::Default,
                    "a fresh window reports the default arrow")) {
            return 20;
        }
        window->set_cursor(tessera::hal::CursorShape::Pointer);
        pump_messages(*platform);
        (void)window->poll_events(events);
        if (!expect(window->metrics().cursor == tessera::hal::CursorShape::Pointer,
                    "a pointer request is reported as the resolved shape")) {
            return 21;
        }
        window->set_cursor(tessera::hal::CursorShape::Text);
        pump_messages(*platform);
        (void)window->poll_events(events);
        if (!expect(window->metrics().cursor == tessera::hal::CursorShape::Text,
                    "a later shape overrides the pointer")) {
            return 22;
        }
        window->set_cursor(tessera::hal::CursorShape::Default);
        pump_messages(*platform);
        (void)window->poll_events(events);
        if (!expect(window->metrics().cursor == tessera::hal::CursorShape::Default,
                    "returning to the default arrow is reported")) {
            return 23;
        }
    }

    window->hide();
    window->show();
    pump_messages(*platform);
    (void)window->poll_events(events);

    // The raw filter (issue #1849) sees the WndProc message first and may consume it: a consumed
    // WM_CLOSE never reaches Tessera, while the same message after clearing the filter still does.
    {
        RawFilterRecord filter;
        if (!expect(window->supports_raw_event_filter(),
                    "the Win32 backend supports the raw filter")) {
            return 26;
        }
        window->set_raw_event_filter(&consume_close, &filter);
        if (!expect(PostMessageW(hwnd, WM_CLOSE, 0, 0) != FALSE, "WM_CLOSE is posted")) {
            return 27;
        }
        pump_messages(*platform);
        if (!expect(filter.seen > 0 && filter.saw_close, "the raw filter saw the WM_CLOSE") ||
            !expect(window->poll_events(events) == 0,
                    "a consumed WM_CLOSE never reaches Tessera")) {
            return 28;
        }
        window->set_raw_event_filter(nullptr);
    }

    window->close();
    pump_messages(*platform);
    const std::size_t close_count = window->poll_events(events);
    if (!expect(contains_event(events, close_count, WindowEventType::Close),
                "close produces a Close event")) {
        return 9;
    }

    // Closing twice is harmless.
    window->close();
    pump_messages(*platform);
    if (!expect(window->poll_events(events) == 0, "second close is a no-op")) {
        return 10;
    }

    window.reset();

    // Invalid descriptors are rejected without creating a native window.
    tessera::hal::WindowDesc invalid = desc;
    invalid.width = 0;
    if (!expect(platform == nullptr || platform->create_window(invalid) == nullptr,
                "zero width is rejected")) {
        return 11;
    }

    std::cout << "window_win32: ok\n";
    return 0;
}
