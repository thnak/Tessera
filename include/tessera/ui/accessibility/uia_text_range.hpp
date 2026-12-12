// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/accessibility/a11y_tree.hpp"

#include <cstdint>
#include <string_view>

namespace tessera::ui::a11y {

// Windows UI Automation text units and range endpoints, repeated as plain enumerators so the
// range arithmetic compiles and is tested on every platform. The numeric values are the Windows
// SDK `TextUnit_*`/`TextPatternRangeEndpoint_*` values; `uia_sdk_probe.cpp` static_asserts them on
// Windows, so a drift is a compile error.
enum class UiaTextUnit : std::int32_t {
    Character = 0,
    Format = 1,
    Word = 2,
    Line = 3,
    Paragraph = 4,
    Page = 5,
    Document = 6,
};

enum class UiaTextEndpoint : std::int32_t {
    Start = 0,
    End = 1,
};

// One text range within one snapshot node. Offsets are Unicode code points, which is what UIA
// clients speak (unlike the snapshot's UTF-8 byte offsets); the conversion happens here, the same
// way the AT-SPI bridge converts at its D-Bus boundary.
struct UiaTextRange {
    A11yIndex node = kInvalidIndex;
    std::int32_t start = 0; // inclusive
    std::int32_t end = 0;   // exclusive
};

// Code points in `text` (never negative).
[[nodiscard]] std::int32_t uia_text_length(std::string_view text);

// The code-point range [start, end) as a byte view; both ends clamp to the text and a reversed
// range is empty. A slice never splits a UTF-8 sequence.
[[nodiscard]] std::string_view uia_text_slice(std::string_view text, std::int32_t start,
                                              std::int32_t end);

// The whole-text range of `node`.
[[nodiscard]] UiaTextRange uia_text_range_all(A11yIndex node, std::string_view text);

// The selection segment covering `node` as a code-point range, if any. Returns false when the
// selection has no (or an empty) segment for the node, which is the honest "not selected here"
// answer rather than an invented range. Segments are keyed by `NodeId`, exactly like AT-SPI's.
[[nodiscard]] bool uia_selection_range(const A11ySelection& selection, A11yIndex index,
                                       const A11yNode& node, std::string_view text,
                                       UiaTextRange& out);

// `ITextRangeProvider::Move`: collapse to the start endpoint, then move `count` units. `moved`
// reports how many units were actually traversed (clamped at the text edges, sign preserved).
[[nodiscard]] UiaTextRange uia_text_range_move(std::string_view text, UiaTextRange range,
                                               UiaTextUnit unit, std::int32_t count,
                                               std::int32_t& moved);

// `ITextRangeProvider::ExpandToEnclosingUnit`. Character and Word expand to the unit under the
// range; Line, Paragraph and Document expand to the whole text, because the snapshot carries no
// line/paragraph segmentation yet (the same limit AT-SPI's `GetTextAtOffset` documents). Format
// and Page are not modelled and leave the range unchanged.
[[nodiscard]] UiaTextRange uia_text_range_expand(std::string_view text, UiaTextRange range,
                                                 UiaTextUnit unit);

// `ITextRangeProvider::CompareEndpoints`: negative when the first endpoint precedes the second,
// zero when they name the same position, positive otherwise. Ranges of different nodes compare by
// snapshot index first (pre-order is the document order this snapshot has).
[[nodiscard]] std::int32_t uia_text_range_compare(std::string_view text, const UiaTextRange& first,
                                                  UiaTextEndpoint first_endpoint,
                                                  const UiaTextRange& second,
                                                  UiaTextEndpoint second_endpoint);

// `ITextRangeProvider::MoveEndpointByUnit`: moves one endpoint, clamped so it never crosses the
// other endpoint (a crossing collapses the range). Returns the units actually moved.
[[nodiscard]] std::int32_t uia_text_range_move_endpoint(std::string_view text, UiaTextRange& range,
                                                        UiaTextEndpoint endpoint, UiaTextUnit unit,
                                                        std::int32_t count);

// `ITextRangeProvider::MoveEndpointByRange`: moves `range`'s `endpoint` to `target`'s
// `target_endpoint`. Ranges of different nodes are a caller error (the COM layer returns
// `E_INVALIDARG`); this leaves `range` unchanged.
void uia_text_range_move_endpoint_to(std::string_view text, UiaTextRange& range,
                                     UiaTextEndpoint endpoint, const UiaTextRange& target,
                                     UiaTextEndpoint target_endpoint);

} // namespace tessera::ui::a11y
