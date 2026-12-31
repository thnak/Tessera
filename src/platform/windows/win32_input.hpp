// SPDX-License-Identifier: MIT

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
#include "tessera/ui/key_code.hpp"
#include "win32_pointer_translation.hpp"
#include "win32_text_store_model.hpp"

#include <cstdint>
#include <vector>
#include <windows.h>

namespace tessera::hal {

// The key a `WM_APPCOMMAND` stands for: browser back and forward; unknown for every other command.
[[nodiscard]] inline ui::KeyCode app_command_key(LPARAM lparam) {
    switch (GET_APPCOMMAND_LPARAM(lparam)) {
    case APPCOMMAND_BROWSER_BACKWARD:
        return ui::key::kBrowserBack;
    case APPCOMMAND_BROWSER_FORWARD:
        return ui::key::kBrowserForward;
    default:
        return ui::key::kUnknown;
    }
}

// Translates Win32 mouse, touch/pen (WM_POINTER*, WM_TOUCH fallback), IME/text (WM_IME_*,
// WM_CHAR), wheel, keyboard and character messages into ui::InputEvent and pushes them into the
// application's queue. No Win32 type crosses into ui/. Everything runs on the window's owning
// thread, so the queue's single producer is the UI thread.
class Win32InputTranslator {
public:
    void set_queue(ui::InputQueue* queue) {
        queue_ = queue;
    }

    // True while the queue holds input the application has not consumed yet. A wait uses this to
    // wake for input, since input never becomes a WindowEvent.
    [[nodiscard]] bool pending() const;

    // While a TSF session owns text input, the WM_IME_* composition messages are redundant (TSF
    // bridges legacy IMEs itself) and are swallowed so no composition is reported twice.
    void set_tsf_owned(bool owned) {
        tsf_owned_ = owned;
    }

    // Queues the events a TSF text store produced, in order (issue #1894).
    void push_store_events(std::vector<win32::StoreEvent>&& events);

    // IMM32 fallback: anchors the IME's candidate (and composition) window at the caret rect, in
    // client physical pixels, for IMEs that do not go through TSF.
    static void place_imm_windows(HWND window, const win32::PixelRect& caret);

    // Returns true when the message was fully handled and `result` is the window-procedure result.
    // Messages that are recorded but must still reach the default procedure (system keys, focus)
    // return false.
    bool handle(HWND window, UINT message, WPARAM wparam, LPARAM lparam, LRESULT& result);

private:
    void push(ui::InputEvent event) const;
    [[nodiscard]] ui::InputEvent pointer_event(HWND window, ui::InputEventType type, int x, int y,
                                               ui::Modifier modifiers);
    void pointer_button(HWND window, ui::PointerButton button, bool down, LPARAM lparam,
                        WPARAM wparam);
    void pointer_message(HWND window, WPARAM wparam, win32::PointerMessage message);
    void touch_input(HWND window, WPARAM wparam, LPARAM lparam);
    void ime_composition(HWND window, LPARAM lparam);
    void cancel_pointer(HWND window);

    ui::InputQueue* queue_ = nullptr;
    std::uint32_t buttons_down_ = 0;
    float last_x_ = 0.0f;
    float last_y_ = 0.0f;
    bool has_last_ = false;
    wchar_t high_surrogate_ = 0;
    bool tsf_owned_ = false;
};

} // namespace tessera::hal
