// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace tessera::ui::a11y {

// Which caret/selection move a queued action request carries (issue #1326 tail T3b). Kept apart
// from `Action` because the engine's action bitmask models invocations, not text positions, and a
// `Caret` request has no meaningful action bit to carry. AT-SPI's `SetCaretOffset`/`SetSelection`
// and UIA's `ITextRangeProvider::Select` queue the same requests, so both bridges and both action
// rings name this one type.
enum class TextSelectionRequest : std::uint8_t {
    None = 0,
    Caret, // collapse at selection_start (== selection_end)
    Range, // select [selection_start, selection_end)
};

} // namespace tessera::ui::a11y
