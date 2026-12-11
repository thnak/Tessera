// SPDX-License-Identifier: MIT
//
// Selection over static text (issue #279). See `selection_controller.hpp` for the shape and why it
// is separate from `EditController`.

#include "edit_grapheme.hpp"
#include "tessera/ui/text/selection_controller.hpp"
#include "text_breaks.hpp"

#include <algorithm>

namespace tessera::ui::text {
namespace {

// The segment of `boundaries` containing `offset`: the last segment whose start is at or before
// it, so a caret exactly on a boundary belongs to the segment that starts there (and a caret at
// `text.size()` belongs to the last segment).
std::size_t segment_at(const BreakBoundaries& boundaries, std::size_t offset) {
    std::size_t index = 0;
    while (index + 2 < boundaries.offsets.size() && boundaries.offsets[index + 1] <= offset) {
        ++index;
    }
    return index;
}

// An expansion's ends snapped to cluster boundaries: the start down to its cluster's start, the
// end up to its cluster's end. A word boundary can fall inside a cluster (the builtin engine
// splits at code-point class changes, e.g. inside a ZWJ sequence); a copy range must not.
SelectionRange snapped(std::string_view text, std::size_t begin, std::size_t end) {
    SelectionRange range;
    range.start.offset = edit_detail::snap_to_cluster(text, begin);
    const std::size_t snapped_end = edit_detail::snap_to_cluster(text, end);
    range.end.offset = snapped_end == end ? end : edit_detail::next_cluster(text, snapped_end);
    return range;
}

} // namespace

std::string_view SelectionRange::of(std::string_view text) const noexcept {
    if (!is_readable()) {
        return {};
    }
    // A text that shrank between the press and the read is clamped rather than asserted: text can
    // change under a gesture (a label bound to a cell, a locale switch), and a `substr` past the
    // end is undefined behaviour for a case the caller cannot prevent.
    const std::size_t begin = std::min(start.offset, text.size());
    const std::size_t end_offset = std::min(end.offset, text.size());
    if (end_offset <= begin) {
        return {};
    }
    return text.substr(begin, end_offset - begin);
}

std::size_t SelectionController::caret_at(const SelectionTarget& target) {
    // A caller-resolved caret wins (issue #1326 slice 2): the host hit-tested with the painted
    // advances and the aligned content box, which the stub hit test below cannot reproduce.
    if (target.caret.has_value()) {
        return std::min(*target.caret, target.text.size());
    }
    const TextHit hit = hit_test_point(target.text, target.style, target.constraints, target.x,
                                       target.y, target.metrics);
    return hit.byte_offset;
}

SelectionRange SelectionController::expanded_at(std::string_view text, std::size_t offset,
                                                bool paragraph) {
    if (paragraph) {
        // The LF-delimited block around the caret: `line_start`/`line_end` are LF-based on
        // purpose (they are paragraph helpers, not UAX #14 opportunities), and the result is
        // snapped so a cluster straddling an LF can never be split either.
        const std::size_t begin = edit_detail::line_start(text, static_cast<EditOffset>(offset));
        const std::size_t end = edit_detail::line_end(text, static_cast<EditOffset>(offset));
        return snapped(text, begin, end);
    }
    const WordSet set = word_set(text);
    if (set.boundaries.offsets.size() < 2U) {
        // Empty text: nothing to expand (callers already refuse empty text, but the helper is
        // total).
        return {};
    }
    // The segment containing the caret, whatever its class: a caret on whitespace or punctuation
    // selects that segment, not an adjacent word - the user clicked there, and jumping to a
    // neighbour would select text they did not.
    const std::size_t index = segment_at(set.boundaries, offset);
    return snapped(text, set.boundaries.offsets[index], set.boundaries.offsets[index + 1]);
}

SelectionGesture SelectionController::press(const SelectionTarget& target, std::uint32_t clicks) {
    clear();
    if (target.node == 0 || target.text.empty() || !target.selectable) {
        // `none`, an empty label, or no text under the pointer: the gesture starts nothing. The
        // caller can still drag, and every `drag` will be ignored, which is what CSS does.
        return SelectionGesture::Ignored;
    }
    if (target.user_select == UserSelect::All) {
        // The whole element, without a hit test: the answer is the element, so measuring where the
        // press landed would only be a way to reach the same result by a longer route.
        gesture_ = SelectionGesture::All;
        anchor_ = SelectionPoint{.node = target.node, .offset = 0};
        range_.start = anchor_;
        range_.end = SelectionPoint{.node = target.node, .offset = target.text.size()};
        last_ = range_;
        return SelectionGesture::All;
    }
    gesture_ = SelectionGesture::Caret;
    const std::size_t offset = caret_at(target);
    if (clicks >= 2U) {
        // A repeated press expands (issue #1326): 2 to the word segment under the caret, 3 or
        // more to its paragraph. The anchor stays at the caret the press resolved to, so a drag
        // after the expansion extends from there exactly as it does after a collapsed caret;
        // the range is the expanded one, readable immediately, as `all`'s is.
        const SelectionRange expanded = expanded_at(target.text, offset, clicks >= 3U);
        anchor_ = SelectionPoint{.node = target.node, .offset = offset};
        range_.start = SelectionPoint{.node = target.node, .offset = expanded.start.offset};
        range_.end = SelectionPoint{.node = target.node, .offset = expanded.end.offset};
        last_ = range_;
        return SelectionGesture::Caret;
    }
    anchor_ = SelectionPoint{.node = target.node, .offset = offset};
    // A press with no drag is a collapsed caret, not a selection: `is_readable()` is false for it,
    // so a copy attempted before the pointer moves copies nothing. That is what CSS does, and it
    // keeps "clicked in a paragraph" from replacing the clipboard with one character.
    range_.start = anchor_;
    range_.end = anchor_;
    last_ = range_;
    return SelectionGesture::Caret;
}

bool SelectionController::drag(const SelectionTarget& target) {
    if (gesture_ == SelectionGesture::Ignored || range_.start.node == 0) {
        return false;
    }
    // `user-select: all` holds the whole element for the gesture: a drag inside it must not shrink
    // the selection to two carets, which is the one way `all` differs from a press that happened to
    // cover the text.
    if (gesture_ == SelectionGesture::All) {
        return false;
    }
    // The drag must stay in the anchor's node. A pointer that leaves a label for a different one
    // would otherwise produce a range addressing bytes of a string the anchor never named, which
    // `is_readable()` refuses but which would silently end the gesture - better to ignore the move
    // and keep the selection the user can see.
    if (target.node != anchor_.node) {
        return false;
    }
    // And the policy is re-read on every move, not only at the press: a drag that enters a
    // `user-select: none` node - or a subtree whose value changed under the gesture - must not
    // extend into it.
    if (!target.selectable) {
        return false;
    }
    const std::size_t offset = caret_at(target);
    // Byte order, not drag order: a right-to-left drag reports the same range as a left-to-right
    // one over the same characters, so a copy never depends on which way the pointer travelled.
    SelectionRange next{};
    if (offset <= anchor_.offset) {
        next.start = SelectionPoint{.node = anchor_.node, .offset = offset};
        next.end = anchor_;
    } else {
        next.start = anchor_;
        next.end = SelectionPoint{.node = anchor_.node, .offset = offset};
    }
    if (next.start.offset == last_.start.offset && next.end.offset == last_.end.offset &&
        next.start.node == last_.start.node && next.end.node == last_.end.node) {
        return false;
    }
    range_ = next;
    last_ = next;
    return true;
}

void SelectionController::release() noexcept {
    // The range stays: a released selection is still a selection, which is what makes `Ctrl+C`
    // after a drag mean anything. `dragging()` goes false because the gesture is over, not because
    // the range went away.
    gesture_ = SelectionGesture::Ignored;
}

void SelectionController::clear() noexcept {
    gesture_ = SelectionGesture::Ignored;
    range_ = SelectionRange{};
    last_ = SelectionRange{};
    anchor_ = SelectionPoint{};
}

std::string_view copy_text(std::string_view text, const SelectionRange& range) noexcept {
    // `none` text never reaches a range: `press` refuses to start one on it and `drag` re-checks on
    // every move. So the only rule this function adds is the shape one - an unreadable range copies
    // nothing rather than the whole string, which is the failure mode a careless `substr` would
    // have.
    return range.of(text);
}

} // namespace tessera::ui::text
