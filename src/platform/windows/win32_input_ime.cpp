// SPDX-License-Identifier: MIT

#include "win32_ime_translation.hpp"
#include "win32_input.hpp"

#include <algorithm>
#include <array>
#include <imm.h>

namespace tessera::hal {

void Win32InputTranslator::push_store_events(std::vector<win32::StoreEvent>&& events) {
    for (win32::StoreEvent& store_event : events) {
        win32::ImeStrings strings;
        ui::InputEvent event;
        const auto copy = [](const std::u16string& text,
                             std::array<char16_t, win32::kMaxImeStringUnits>& out,
                             std::size_t& length) {
            length = std::min(text.size(), out.size());
            std::copy_n(text.begin(), length, out.begin());
            return text.size() > out.size();
        };
        switch (store_event.kind) {
        case win32::StoreEvent::Kind::CompositionStart:
            event.type = ui::InputEventType::CompositionStart;
            push(event);
            break;
        case win32::StoreEvent::Kind::CompositionUpdate:
            strings.has_composition = true;
            strings.composition_truncated =
                copy(store_event.text, strings.composition, strings.composition_length);
            strings.cursor = store_event.cursor;
            if (win32::composition_event(strings, event)) {
                push(event);
            }
            break;
        case win32::StoreEvent::Kind::Commit:
            strings.has_result = true;
            strings.result_truncated =
                copy(store_event.text, strings.result, strings.result_length);
            if (win32::result_event(strings, event)) {
                push(event);
            }
            break;
        case win32::StoreEvent::Kind::CompositionEnd:
            event.type = ui::InputEventType::CompositionEnd;
            push(event);
            break;
        }
    }
}

void Win32InputTranslator::place_imm_windows(HWND window, const win32::PixelRect& caret) {
    const HIMC context = ImmGetContext(window);
    if (context == nullptr) {
        return;
    }
    COMPOSITIONFORM composition{};
    composition.dwStyle = CFS_POINT;
    composition.ptCurrentPos = POINT{caret.x, caret.y};
    ImmSetCompositionWindow(context, &composition);
    // Exclude the caret line so the list opens below it instead of over the text being composed.
    CANDIDATEFORM candidate{};
    candidate.dwStyle = CFS_EXCLUDE;
    candidate.ptCurrentPos = POINT{caret.x, caret.y + caret.height};
    candidate.rcArea =
        RECT{caret.x, caret.y, caret.x + std::max(caret.width, 1), caret.y + caret.height};
    ImmSetCandidateWindow(context, &candidate);
    ImmReleaseContext(window, context);
}

void Win32InputTranslator::ime_composition(HWND window, LPARAM lparam) {
    const HIMC context = ImmGetContext(window);
    if (context == nullptr) {
        return;
    }

    win32::ImeStrings strings;
    // Reads a GCS_* string into the bounded buffer; returns true when the platform string was
    // longer than the buffer and was cut on read.
    const auto read = [context](DWORD kind, std::array<char16_t, win32::kMaxImeStringUnits>& buffer,
                                std::size_t& length) -> bool {
        const LONG bytes = ImmGetCompositionStringW(context, kind, nullptr, 0);
        if (bytes <= 0) {
            return false; // absent or empty
        }
        const std::size_t units = static_cast<std::size_t>(bytes) / sizeof(char16_t);
        const std::size_t copied_units = std::min(units, buffer.size());
        const LONG copied = ImmGetCompositionStringW(
            context, kind, buffer.data(), static_cast<DWORD>(copied_units * sizeof(char16_t)));
        if (copied <= 0) {
            return false;
        }
        length = static_cast<std::size_t>(copied) / sizeof(char16_t);
        return units > buffer.size();
    };

    const DWORD flags = static_cast<DWORD>(lparam);
    if ((flags & GCS_COMPSTR) != 0) {
        strings.has_composition = true;
        strings.composition_truncated =
            read(GCS_COMPSTR, strings.composition, strings.composition_length);
        const LONG cursor = ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0);
        if (cursor >= 0) {
            strings.cursor = static_cast<std::uint32_t>(cursor);
        }
    }
    if ((flags & GCS_RESULTSTR) != 0) {
        strings.has_result = true;
        strings.result_truncated = read(GCS_RESULTSTR, strings.result, strings.result_length);
    }
    ImmReleaseContext(window, context);

    ui::InputEvent event;
    // Committed text first, then the (usually empty) new composition state.
    if (win32::result_event(strings, event)) {
        push(event);
    }
    if (win32::composition_event(strings, event)) {
        push(event);
    }
}
} // namespace tessera::hal