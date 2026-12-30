// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/properties/property_registry.hpp"

// The `grid-area` shorthand the property registry delegates (docs/specs/grid-v1.md section 3.2).
namespace tessera::ui::style {

// `grid-area: <row-start> [/ <column-start> [/ <row-end> [/ <column-end>]]]`, expanded to
// `grid-row` and `grid-column` (V1 has no `-start`/`-end` longhands). An omitted side copies the
// matching start when that is a name and is `auto` otherwise, as the CSS shorthand does. A side
// that is not a valid line makes the whole declaration unsupported.
[[nodiscard]] PropertyExpansionResult expand_grid_area_shorthand(const Declaration& declaration);

// `grid-template`: `grid-template-rows`, `-columns` and `-areas` in one declaration.
[[nodiscard]] PropertyExpansionResult
expand_grid_template_shorthand(const Declaration& declaration);

} // namespace tessera::ui::style
