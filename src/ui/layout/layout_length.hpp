// SPDX-License-Identifier: MIT
//
// Reading a computed CSS length: the typed parser every layout consumer shares. The
// `apply_size_containment` half that faced the old engine was deleted with the adapter (ADR-143
// slice 7); the
// formatting contexts apply the same rules through `contains_inline_size`/`has_auto_width`.

#pragma once

#include "length_types.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::layout {

// Reads a registered length property from the typed style delta (ADR-085 slices 4 and 7f). Every
// length unit is typed: px, %, em/rem/pt (against `viewport.font_size` / the 16px root), the
// viewport units the shared table names (issue #691) and the container-query units against
// `viewport.container`. No text parser runs here. `nullopt` means the property is absent, a hole
// with no typed form, or a `cq*` unit with no eligible ancestor container - which makes the
// declaration behave as unset, never a viewport fallback.
[[nodiscard]] std::optional<Length> typed_length(const style::ComputedStyle& style,
                                                 style::PropertyId id,
                                                 const LayoutViewport& viewport);
[[nodiscard]] inline std::optional<Length> typed_length(const style::ComputedStyle& style,
                                                        style::PropertyRef name,
                                                        const LayoutViewport& viewport) {
    return typed_length(style, name.id, viewport);
}

// Resolves one typed length component (`ValueTag::Length`/`Number`/`Percent`) against `viewport`;
// used by the table model's typed `border-spacing` aggregate.
[[nodiscard]] Length resolve_typed_length(const style::ComputedValue& value,
                                          const LayoutViewport& viewport);

// How many times, on this thread, a typed viewport unit (`vw`, `vh`, `vmin`, ...) resolved against
// the layout viewport, the only way a length reads the viewport size. A caller that applies a
// style compares the count before and after to learn whether that style depends on the viewport.
[[nodiscard]] std::uint64_t viewport_unit_reads() noexcept;

// Whether `style` is a query container that contains its inline axis, and whether its width is
// `auto`. A box that is stretched by its parent (a block child, a grid item) takes its area's
// width instead of the containment zero, which only stands for a shrink-to-fit box.
[[nodiscard]] bool contains_inline_size(const style::ComputedStyle& style);
[[nodiscard]] bool has_auto_width(const style::ComputedStyle& style);

} // namespace tessera::ui::layout
