// SPDX-License-Identifier: MIT

#include "win32_text_input.hpp"
#include "window_display_win.hpp"

#include <cmath>
#include <utility>

namespace tessera::hal::detail {

void Win32TextInput::attach(HWND window, Win32InputTranslator& input) {
    window_ = window;
    const bool available =
        tsf_.initialize(window, [&input](std::vector<win32::StoreEvent>&& events) {
            input.push_store_events(std::move(events));
        });
    input.set_tsf_owned(available);
}

void Win32TextInput::detach(Win32InputTranslator& input) {
    tsf_.shutdown();
    input.set_tsf_owned(false);
}

void Win32TextInput::set_active(bool active) {
    tsf_.set_active(active);
}

void Win32TextInput::set_surrounding(const TextInputSurrounding& surrounding) {
    tsf_.publish_surrounding(surrounding.text, surrounding.cursor, surrounding.anchor);
}

void Win32TextInput::set_rect(const TextInputRect& rect) {
    if (window_ == nullptr) {
        return;
    }
    const float scale = static_cast<float>(win32_window_dpi(window_)) / 96.0F;
    const auto px = [scale](float value) {
        return static_cast<std::int32_t>(std::lround(value * scale));
    };
    const win32::PixelRect caret{px(rect.x), px(rect.y), px(rect.width), px(rect.height)};
    if (tsf_.available()) {
        tsf_.publish_caret_rect(caret);
    } else {
        Win32InputTranslator::place_imm_windows(window_, caret);
    }
}

} // namespace tessera::hal::detail
