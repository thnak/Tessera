// SPDX-License-Identifier: MIT
//
// The typed form of a box length or `font-size` written as a math function over context units.

#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/ui/style/values/aggregate_parse.hpp"
#include "typed_parse_internal.hpp"

#include <variant>

namespace tessera::ui::style::detail {

bool takes_length_math(PropertyId property) noexcept {
    switch (property) {
    case PropertyId::Width:
    case PropertyId::Height:
    case PropertyId::MinWidth:
    case PropertyId::MinHeight:
    case PropertyId::MaxWidth:
    case PropertyId::MaxHeight:
    case PropertyId::FlexBasis:
    case PropertyId::FontSize:
    case PropertyId::MarginTop:
    case PropertyId::MarginRight:
    case PropertyId::MarginBottom:
    case PropertyId::MarginLeft:
    case PropertyId::MarginInlineStart:
    case PropertyId::MarginInlineEnd:
    case PropertyId::PaddingTop:
    case PropertyId::PaddingRight:
    case PropertyId::PaddingBottom:
    case PropertyId::PaddingLeft:
    case PropertyId::PaddingInlineStart:
    case PropertyId::PaddingInlineEnd:
    case PropertyId::Top:
    case PropertyId::Right:
    case PropertyId::Bottom:
    case PropertyId::Left:
    case PropertyId::InsetInlineStart:
    case PropertyId::InsetInlineEnd:
    case PropertyId::RowGap:
    case PropertyId::ColumnGap:
    case PropertyId::BorderTopWidth:
    case PropertyId::BorderRightWidth:
    case PropertyId::BorderBottomWidth:
    case PropertyId::BorderLeftWidth:
    case PropertyId::BorderInlineStartWidth:
    case PropertyId::BorderInlineEndWidth:
        return true;
    default:
        return false;
    }
}

namespace {

// Where layout (or, for `font-size`, the cascade) has a basis for a percentage. A border width
// takes none.
bool takes_percent(PropertyId property) noexcept {
    switch (property) {
    case PropertyId::BorderTopWidth:
    case PropertyId::BorderRightWidth:
    case PropertyId::BorderBottomWidth:
    case PropertyId::BorderLeftWidth:
    case PropertyId::BorderInlineStartWidth:
    case PropertyId::BorderInlineEndWidth:
        return false;
    default:
        return true;
    }
}

} // namespace

std::optional<ComputedValue> parse_length_math_value(PropertyId property, std::string_view text,
                                                     TypedTables& tables, bool count,
                                                     bool inline_values) {
    const auto index = parse_and_intern(tables.aggregates, AggregateKind::LengthMath, text, count);
    if (!index ||
        (!takes_percent(property) &&
         std::get_if<LengthMathValue>(&tables.aggregates.at(*index).value)->has_percent())) {
        return std::nullopt;
    }
    ComputedValue value;
    value.id = property;
    value.tag = inline_values ? ValueTag::InlineRef : ValueTag::Ref;
    value.payload = *index;
    return value;
}

} // namespace tessera::ui::style::detail
