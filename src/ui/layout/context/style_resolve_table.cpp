// SPDX-License-Identifier: MIT
//
// The table half of the computed-style mapping (ADR-143 slice 6): the `display` classification
// (`TablePart`), the keywords the table context reads (`border-collapse`, `table-layout`,
// `caption-side`, a cell's `vertical-align: baseline`) and `border-spacing`. Split out of
// style_resolve.cpp, which is at its source-size budget.

#include "context/style_resolve.hpp"
#include "context/style_resolve_internal.hpp"
#include "layout_length.hpp"
#include "layout_style.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/keyword.hpp"

#include <cstdint>
#include <string_view>
#include <variant>

namespace tessera::ui::layout::ctx {

namespace {

using style::ComputedStyle;

bool keyword_is(const ComputedStyle& computed, style::PropertyId id, style::KeywordRef keyword) {
    return detail::read_keyword(computed, id).is(keyword);
}

TablePart table_part_of(const detail::KeywordRead& display) noexcept {
    if (display.is("table") || display.is("inline-table")) {
        return TablePart::Table;
    }
    if (display.is("table-caption")) {
        return TablePart::Caption;
    }
    if (display.is("table-column-group")) {
        return TablePart::ColumnGroup;
    }
    if (display.is("table-column")) {
        return TablePart::Column;
    }
    if (display.is("table-header-group")) {
        return TablePart::HeaderGroup;
    }
    if (display.is("table-row-group")) {
        return TablePart::RowGroup;
    }
    if (display.is("table-footer-group")) {
        return TablePart::FooterGroup;
    }
    if (display.is("table-row")) {
        return TablePart::Row;
    }
    if (display.is("table-cell")) {
        return TablePart::Cell;
    }
    return TablePart::Other;
}

} // namespace

ResolvedTableFlags resolve_table_flags(const ComputedStyle& computed) {
    ResolvedTableFlags out;
    out.part = table_part_of(detail::read_keyword(computed, style::PropertyId::Display));
    if (keyword_is(computed, style::PropertyId::BorderCollapse, "collapse")) {
        out.flags |= table_flags::kCollapse;
    }
    if (keyword_is(computed, style::PropertyId::TableLayout, "fixed")) {
        out.flags |= table_flags::kFixedLayout;
    }
    if (keyword_is(computed, style::PropertyId::CaptionSide, "bottom")) {
        out.flags |= table_flags::kCaptionBottom;
    }
    if (detail::read_keyword(computed, style::PropertyId::VerticalAlign).is("baseline")) {
        out.flags |= table_flags::kCellBaseline;
    }
    return out;
}

namespace resolve_detail {

void read_border_spacing(const ComputedStyle& computed, const LayoutViewport& viewport, Length& x,
                         Length& y) {
    const style::AggregateValue* value = computed.aggregate(style::PropertyId::BorderSpacing);
    if (value == nullptr) {
        return;
    }
    if (const auto* spacing = std::get_if<style::BorderSpacingValue>(value)) {
        x = resolve_typed_length(spacing->horizontal, viewport);
        y = resolve_typed_length(spacing->vertical, viewport);
    }
}

} // namespace resolve_detail

} // namespace tessera::ui::layout::ctx
