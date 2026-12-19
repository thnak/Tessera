// SPDX-License-Identifier: MIT
//
// Typed readers for the grid engine (ADR-085 slice 7f): a style length/percentage maps to the
// grid track size without re-parsing text, and a keyword property returns its typed text (or the
// raw value when untyped). Internal to src/ui/layout.

#pragma once

#include "layout_style.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"

namespace tessera::ui::layout::detail {

inline bool grid_track_size_from_style(const style::ComputedStyle& style, style::PropertyId id,
                                       style::GridTrackSize& out) {
    const auto typed = style.effective_typed(id);
    if (!typed) {
        return false;
    }
    switch (typed->tag) {
    case style::ValueTag::Length: {
        style::GridLengthUnit unit = style::GridLengthUnit::None;
        switch (typed->unit) {
        case style::Unit::Px:
            unit = style::GridLengthUnit::Px;
            break;
        case style::Unit::Em:
            unit = style::GridLengthUnit::Em;
            break;
        case style::Unit::Rem:
            unit = style::GridLengthUnit::Rem;
            break;
        case style::Unit::Pt:
            unit = style::GridLengthUnit::Pt;
            break;
        case style::Unit::Vw:
            unit = style::GridLengthUnit::Vw;
            break;
        case style::Unit::Vh:
            unit = style::GridLengthUnit::Vh;
            break;
        case style::Unit::Vmin:
            unit = style::GridLengthUnit::Vmin;
            break;
        case style::Unit::Vmax:
            unit = style::GridLengthUnit::Vmax;
            break;
        case style::Unit::Svw:
            unit = style::GridLengthUnit::Svw;
            break;
        case style::Unit::Svh:
            unit = style::GridLengthUnit::Svh;
            break;
        case style::Unit::Svmin:
            unit = style::GridLengthUnit::Svmin;
            break;
        case style::Unit::Svmax:
            unit = style::GridLengthUnit::Svmax;
            break;
        case style::Unit::Lvw:
            unit = style::GridLengthUnit::Lvw;
            break;
        case style::Unit::Lvh:
            unit = style::GridLengthUnit::Lvh;
            break;
        case style::Unit::Lvmin:
            unit = style::GridLengthUnit::Lvmin;
            break;
        case style::Unit::Lvmax:
            unit = style::GridLengthUnit::Lvmax;
            break;
        case style::Unit::Dvw:
            unit = style::GridLengthUnit::Dvw;
            break;
        case style::Unit::Dvh:
            unit = style::GridLengthUnit::Dvh;
            break;
        case style::Unit::Dvmin:
            unit = style::GridLengthUnit::Dvmin;
            break;
        case style::Unit::Dvmax:
            unit = style::GridLengthUnit::Dvmax;
            break;
        default:
            return false; // container units are not part of the grid grammar
        }
        out = style::GridTrackSize{style::GridTrackKind::Fixed, typed->as_float(), unit};
        return true;
    }
    case style::ValueTag::Percent:
        out = style::GridTrackSize{style::GridTrackKind::Percent, typed->as_float(),
                                   style::GridLengthUnit::None};
        return true;
    case style::ValueTag::Number:
        out = style::GridTrackSize{style::GridTrackKind::Fixed, typed->as_float(),
                                   style::GridLengthUnit::Px};
        return true;
    case style::ValueTag::Integer:
        out = style::GridTrackSize{style::GridTrackKind::Fixed,
                                   static_cast<float>(static_cast<std::int32_t>(typed->payload)),
                                   style::GridLengthUnit::Px};
        return true;
    default:
        return false; // `normal`, `auto`, unsupported
    }
}

inline style::StyleValue grid_keyword_or_raw(const style::ComputedStyle& style,
                                             style::PropertyId id) {
    if (const auto typed = style.effective_typed(id)) {
        if (typed->tag == style::ValueTag::Keyword ||
            typed->tag == style::ValueTag::InlineKeyword) {
            return style::StyleValue{style.typed_keyword(id)};
        }
        return style::StyleValue{};
    }
    return style.find(id);
}

} // namespace tessera::ui::layout::detail
