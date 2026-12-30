// SPDX-License-Identifier: MIT

#include "win32_text_input.hpp"
#include "window_display_win.hpp"

#include <cmath>
#include <inputscope.h>
#include <utility>

namespace tessera::hal::detail {
namespace {

InputScope scope_of(TextInputPurpose purpose) {
    switch (purpose) {
    case TextInputPurpose::Normal:
        break;
    case TextInputPurpose::Password:
        return IS_PASSWORD;
    case TextInputPurpose::Number:
        return IS_NUMBER;
    case TextInputPurpose::Email:
        return IS_EMAIL_SMTPEMAILADDRESS;
    case TextInputPurpose::Url:
        return IS_URL;
    case TextInputPurpose::Phone:
        return IS_TELEPHONE_FULLTELEPHONENUMBER;
    }
    return IS_DEFAULT;
}

// `SetInputScope` from msctf.dll, loaded by name so no import library is added. GetProcAddress
// returns FARPROC; the union-free two-step cast keeps C4191 quiet (see window_backdrop.cpp).
using SetInputScopeFn = HRESULT(WINAPI*)(HWND, InputScope);

SetInputScopeFn set_input_scope_fn() {
    static const SetInputScopeFn fn = [] {
        const HMODULE module = LoadLibraryExW(L"msctf.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const FARPROC proc = module != nullptr ? GetProcAddress(module, "SetInputScope") : nullptr;
        return reinterpret_cast<SetInputScopeFn>(reinterpret_cast<void*>(proc));
    }();
    return fn;
}

} // namespace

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

void Win32TextInput::set_purpose(TextInputPurpose purpose) {
    const SetInputScopeFn set_scope = set_input_scope_fn();
    if (window_ != nullptr && set_scope != nullptr) {
        (void)set_scope(window_, scope_of(purpose));
    }
}

} // namespace tessera::hal::detail
