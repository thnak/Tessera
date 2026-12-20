// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The document a TSF text store (ITextStoreACP) exposes for the focused text field, as plain
// C++ so the edit, selection and composition rules are unit-testable without an HWND or an IME
// (issue #1894). The model never includes <windows.h>: the COM store translates ITextStoreACP
// calls into the operations below and drains the resulting `StoreEvent`s into the input queue.
//
// All positions are ACPs: UTF-16 code unit offsets into the document the application published
// (`TextInputSurrounding`, which may be a window around the caret of a long field).

namespace tessera::hal::win32 {

struct AcpRange {
    std::int32_t start = 0;
    std::int32_t end = 0;
    friend bool operator==(const AcpRange&, const AcpRange&) = default;
};

// Caret/preedit rectangle in client physical pixels, the unit GetTextExt answers in.
struct PixelRect {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
    friend bool operator==(const PixelRect&, const PixelRect&) = default;
};

// One input-queue event the model asks for, in order. The translator maps them onto
// CompositionStart/CompositionUpdate/EditText/CompositionEnd.
struct StoreEvent {
    enum class Kind : std::uint8_t { CompositionStart, CompositionUpdate, Commit, CompositionEnd };
    Kind kind = Kind::CompositionStart;
    std::u16string text;
    // CompositionUpdate: cursor as UTF-16 code units inside `text`.
    std::uint32_t cursor = 0;
};

// What a surrounding-text publish changed, so the store can raise the matching TSF notification.
enum class StoreChange : std::uint8_t { None, Selection, Text };

class TextStoreModel {
public:
    // Replaces the document from the application's published surrounding text (UTF-8, cursor and
    // anchor are byte offsets). Ignored while a composition is active: the preedit lives only in
    // this model until it is committed, and the application's buffer does not contain it.
    StoreChange set_surrounding(std::string_view utf8, std::uint32_t cursor_byte,
                                std::uint32_t anchor_byte);

    void set_caret_rect(const PixelRect& rect) {
        caret_rect_ = rect;
    }
    [[nodiscard]] const PixelRect& caret_rect() const {
        return caret_rect_;
    }

    [[nodiscard]] std::int32_t length() const {
        return static_cast<std::int32_t>(document_.size());
    }
    [[nodiscard]] AcpRange selection() const {
        return selection_;
    }
    // Clamps both ends into the document and orders them.
    [[nodiscard]] AcpRange clamp(AcpRange range) const;
    [[nodiscard]] std::u16string_view text(AcpRange range) const;

    void set_selection(AcpRange range);

    // SetText: replaces `range` with `text` and returns the range the new text now occupies. The
    // selection collapses to the end of the new text when it touched the replaced range, and
    // positions after the range shift by the length change.
    AcpRange replace(AcpRange range, std::u16string_view text);
    // InsertTextAtSelection: replace(selection(), text).
    AcpRange insert_at_selection(std::u16string_view text);

    // ITfContextOwnerCompositionSink notifications.
    void composition_started(AcpRange range);
    void composition_updated(AcpRange range);
    void composition_ended();
    [[nodiscard]] bool composing() const {
        return composing_;
    }
    [[nodiscard]] AcpRange composition() const {
        return composition_;
    }

    // Drops the document, selection, composition and queued events (the field lost focus).
    void reset();

    // Events produced since the last call, coalesced: edits during one lock become at most one
    // CompositionUpdate, and text inserted outside a composition becomes one Commit unless the
    // same lock then starts a composition over it (how an IME opens a composition).
    [[nodiscard]] std::vector<StoreEvent> take_events();

private:
    void shift_after(std::int32_t position, std::int32_t delta);
    [[nodiscard]] std::int32_t cursor_in_composition() const;

    std::u16string document_;
    AcpRange selection_{};
    AcpRange composition_{};
    PixelRect caret_rect_{};
    bool composing_ = false;
    bool update_pending_ = false;
    std::u16string pending_commit_;
    std::vector<StoreEvent> events_;
};

// UTF-8 -> UTF-16 (malformed bytes become U+FFFD) and the UTF-16 offset of a UTF-8 byte offset
// (an offset inside a sequence snaps to its start).
[[nodiscard]] std::u16string utf8_to_utf16(std::string_view utf8);
[[nodiscard]] std::int32_t utf16_offset_of_byte(std::string_view utf8, std::uint32_t byte_offset);

} // namespace tessera::hal::win32
