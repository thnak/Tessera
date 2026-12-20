// SPDX-License-Identifier: MIT

#include "win32_text_store_model.hpp"

#include <algorithm>
#include <utility>

namespace tessera::hal::win32 {
namespace {

constexpr char16_t kReplacement = u'\uFFFD';

// Decodes one code point at `index`; returns its byte length (>= 1). Malformed input yields U+FFFD.
std::size_t decode(std::string_view in, std::size_t index, char32_t& out) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(in[i]); };
    const unsigned char lead = byte(index);
    std::size_t length = 1;
    char32_t value = lead;
    if (lead < 0x80) {
        out = lead;
        return 1;
    }
    if ((lead & 0xE0U) == 0xC0U) {
        length = 2;
        value = lead & 0x1FU;
    } else if ((lead & 0xF0U) == 0xE0U) {
        length = 3;
        value = lead & 0x0FU;
    } else if ((lead & 0xF8U) == 0xF0U) {
        length = 4;
        value = lead & 0x07U;
    } else {
        out = kReplacement;
        return 1;
    }
    if (index + length > in.size()) {
        out = kReplacement;
        return 1;
    }
    for (std::size_t i = 1; i < length; ++i) {
        const unsigned char next = byte(index + i);
        if ((next & 0xC0U) != 0x80U) {
            out = kReplacement;
            return 1;
        }
        value = (value << 6) | (next & 0x3FU);
    }
    out = value > 0x10FFFFU ? kReplacement : value;
    return length;
}

void append_utf16(char32_t codepoint, std::u16string& out) {
    if (codepoint >= 0x10000U) {
        const char32_t offset = codepoint - 0x10000U;
        out.push_back(static_cast<char16_t>(0xD800U + (offset >> 10)));
        out.push_back(static_cast<char16_t>(0xDC00U + (offset & 0x3FFU)));
    } else {
        out.push_back(static_cast<char16_t>(codepoint));
    }
}

} // namespace

std::u16string utf8_to_utf16(std::string_view utf8) {
    std::u16string out;
    out.reserve(utf8.size());
    for (std::size_t index = 0; index < utf8.size();) {
        char32_t codepoint = 0;
        index += decode(utf8, index, codepoint);
        append_utf16(codepoint, out);
    }
    return out;
}

std::int32_t utf16_offset_of_byte(std::string_view utf8, std::uint32_t byte_offset) {
    std::int32_t units = 0;
    for (std::size_t index = 0; index < utf8.size() && index < byte_offset;) {
        char32_t codepoint = 0;
        const std::size_t length = decode(utf8, index, codepoint);
        if (index + length > byte_offset) {
            break; // inside a sequence: snap to its start
        }
        index += length;
        units += codepoint >= 0x10000U ? 2 : 1;
    }
    return units;
}

StoreChange TextStoreModel::set_surrounding(std::string_view utf8, std::uint32_t cursor_byte,
                                            std::uint32_t anchor_byte) {
    if (composing_) {
        return StoreChange::None;
    }
    std::u16string next = utf8_to_utf16(utf8);
    const AcpRange selection{utf16_offset_of_byte(utf8, anchor_byte),
                             utf16_offset_of_byte(utf8, cursor_byte)};
    const AcpRange ordered{std::min(selection.start, selection.end),
                           std::max(selection.start, selection.end)};
    const bool text_changed = next != document_;
    const bool selection_changed = ordered != selection_;
    document_ = std::move(next);
    selection_ = ordered;
    pending_commit_.clear();
    if (text_changed) {
        return StoreChange::Text;
    }
    return selection_changed ? StoreChange::Selection : StoreChange::None;
}

AcpRange TextStoreModel::clamp(AcpRange range) const {
    const std::int32_t size = length();
    range.start = std::clamp(range.start, 0, size);
    range.end = std::clamp(range.end, 0, size);
    if (range.start > range.end) {
        std::swap(range.start, range.end);
    }
    return range;
}

std::u16string_view TextStoreModel::text(AcpRange range) const {
    range = clamp(range);
    return std::u16string_view(document_).substr(static_cast<std::size_t>(range.start),
                                                 static_cast<std::size_t>(range.end - range.start));
}

void TextStoreModel::set_selection(AcpRange range) {
    selection_ = clamp(range);
    if (composing_) {
        update_pending_ = true; // the preedit cursor moved
    }
}

void TextStoreModel::shift_after(std::int32_t position, std::int32_t delta) {
    const auto shift = [&](std::int32_t& value) {
        if (value >= position) {
            value += delta;
        }
    };
    shift(selection_.start);
    shift(selection_.end);
    if (composing_) {
        shift(composition_.end);
    }
}

AcpRange TextStoreModel::replace(AcpRange range, std::u16string_view text) {
    range = clamp(range);
    const std::int32_t removed = range.end - range.start;
    const std::int32_t added = static_cast<std::int32_t>(text.size());
    const bool touched_selection = selection_.end > range.start && selection_.start < range.end;
    document_.replace(static_cast<std::size_t>(range.start), static_cast<std::size_t>(removed),
                      text);
    const std::int32_t new_end = range.start + added;
    // Positions at or after the old end move by the length change; positions inside the replaced
    // range fall to its start, and a selection that touched it collapses after the new text.
    shift_after(range.end, added - removed);
    const auto clip = [&](std::int32_t& value) {
        if (value > range.start && value < range.end) {
            value = range.start;
        }
    };
    clip(selection_.start);
    clip(selection_.end);
    if (touched_selection) {
        selection_ = {new_end, new_end};
    }
    if (composing_) {
        composition_.start = std::min(composition_.start, new_end);
        composition_.end = std::max(composition_.end, composition_.start);
        update_pending_ = true;
    } else if (!text.empty()) {
        pending_commit_.append(text);
    }
    return {range.start, new_end};
}

AcpRange TextStoreModel::insert_at_selection(std::u16string_view text) {
    return replace(selection_, text);
}

void TextStoreModel::composition_started(AcpRange range) {
    if (composing_) {
        return;
    }
    composing_ = true;
    composition_ = clamp(range);
    // Text inserted earlier in the same lock is the composition's first preedit, not a commit.
    pending_commit_.clear();
    update_pending_ = true;
    StoreEvent event;
    event.kind = StoreEvent::Kind::CompositionStart;
    events_.push_back(std::move(event));
}

void TextStoreModel::composition_updated(AcpRange range) {
    if (!composing_) {
        return;
    }
    composition_ = clamp(range);
    update_pending_ = true;
}

void TextStoreModel::composition_ended() {
    if (!composing_) {
        return;
    }
    StoreEvent commit;
    commit.kind = StoreEvent::Kind::Commit;
    commit.text.assign(text(composition_));
    if (!commit.text.empty()) {
        events_.push_back(std::move(commit));
    }
    StoreEvent end;
    end.kind = StoreEvent::Kind::CompositionEnd;
    events_.push_back(std::move(end));
    composing_ = false;
    update_pending_ = false;
    composition_ = {};
}

void TextStoreModel::reset() {
    document_.clear();
    selection_ = {};
    composition_ = {};
    composing_ = false;
    update_pending_ = false;
    pending_commit_.clear();
    events_.clear();
}

std::int32_t TextStoreModel::cursor_in_composition() const {
    return std::clamp(selection_.end, composition_.start, composition_.end) - composition_.start;
}

std::vector<StoreEvent> TextStoreModel::take_events() {
    if (composing_ && update_pending_) {
        StoreEvent update;
        update.kind = StoreEvent::Kind::CompositionUpdate;
        update.text.assign(text(composition_));
        update.cursor = static_cast<std::uint32_t>(cursor_in_composition());
        events_.push_back(std::move(update));
        update_pending_ = false;
    }
    if (!composing_ && !pending_commit_.empty()) {
        StoreEvent commit;
        commit.kind = StoreEvent::Kind::Commit;
        commit.text = std::move(pending_commit_);
        events_.push_back(std::move(commit));
    }
    pending_commit_.clear();
    return std::exchange(events_, {});
}

} // namespace tessera::hal::win32
