// SPDX-License-Identifier: MIT

#include "tessera/ui/style/properties/grid_style.hpp"

namespace tessera::ui::style {

const GridParsedStyle& grid_parsed_style(const ComputedStyle& style) {
    return style.derived<GridParsedStyle>(
        ComputedStyle::DerivedSlot::Grid, [](const ComputedStyle& source) {
            GridParsedStyle parsed;
            const auto parse_template = [&source](PropertyId id, GridTemplate& out) {
                if (const StyleValue value = source.find(id); value != nullptr) {
                    out = parse_grid_template(*value);
                }
            };
            const auto parse_auto_tracks = [&source](PropertyId id, GridTemplate& out) {
                if (const StyleValue value = source.find(id); value != nullptr) {
                    out = parse_grid_auto_tracks(*value);
                }
            };
            parse_template(PropertyId::GridTemplateColumns, parsed.columns);
            parse_template(PropertyId::GridTemplateRows, parsed.rows);
            parse_auto_tracks(PropertyId::GridAutoColumns, parsed.auto_columns);
            parse_auto_tracks(PropertyId::GridAutoRows, parsed.auto_rows);
            if (const StyleValue value = source.find(PropertyId::GridTemplateAreas);
                value != nullptr) {
                parsed.areas = parse_grid_areas(*value);
            }
            if (const StyleValue value = source.find(PropertyId::GridAutoFlow); value != nullptr) {
                parsed.auto_flow = parse_grid_auto_flow(*value);
            }
            if (const StyleValue value = source.find(PropertyId::GridColumn); value != nullptr) {
                parsed.column = parse_grid_line(*value);
            }
            if (const StyleValue value = source.find(PropertyId::GridRow); value != nullptr) {
                parsed.row = parse_grid_line(*value);
            }
            return parsed;
        });
}

} // namespace tessera::ui::style
