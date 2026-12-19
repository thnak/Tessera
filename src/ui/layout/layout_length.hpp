// SPDX-License-Identifier: MIT
//
// Reading a computed CSS length: the piece of style application that `layout_style.cpp` needs but
// that does not belong to it. `layout_style.cpp` applies every property Yoga understands; this is
// the one parser all of them share.
//
// **Why it is its own unit.** `layout_style.cpp` is at its source-size budget - issue #700 needed
// four lines and could not have them - and this block is self-contained: one small struct, one
// accessor and one parser. Moving it lets the next style slice add behaviour instead of splitting
// the file under pressure.

#pragma once

#include "tessera/foundation/value/style_value.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <yoga/Yoga.h>

namespace tessera::ui::layout {

// A parsed `width`/`height`/`margin`/... value. `Invalid` is what every caller treats as "no
// declaration", which is why an unparseable value and a missing one behave the same.
struct Length {
    enum class Kind : std::uint8_t {
        Invalid,
        Auto,
        Points,
        Percent,
    };

    Kind kind = Kind::Invalid;
    float value = 0.0f;
};

// Reads a registered length property from the typed style delta (ADR-085 slices 4 and 7f). Every
// length unit is typed: px, %, em/rem/pt (against `viewport.font_size` / the 16px root), the
// viewport units the shared table names (issue #691) and the container-query units against
// `viewport.container`. No text parser runs here. `nullopt` means the property is absent, a hole
// with no typed form, or a `cq*` unit with no eligible ancestor container - which makes the
// declaration behave as unset, never a viewport fallback.
[[nodiscard]] std::optional<Length> typed_length(const style::ComputedStyle& style,
                                                 const char* name, const LayoutViewport& viewport);

// Resolves one typed length component (`ValueTag::Length`/`Number`/`Percent`) against `viewport`;
// used by the table model's typed `border-spacing` aggregate.
[[nodiscard]] Length resolve_typed_length(const style::ComputedValue& value,
                                          const LayoutViewport& viewport);

// How many times, on this thread, a typed viewport unit (`vw`, `vh`, `vmin`, ...) resolved against
// the layout viewport, the only way a length reads the viewport size. A caller that applies a
// style compares the count before and after to learn whether that style depends on the viewport.
[[nodiscard]] std::uint64_t viewport_unit_reads() noexcept;

// CSS size containment (issue #700): a query container whose `container-type` contains an axis
// sizes that axis from itself, not from its descendants, which keeps a self-referencing
// `@container` rule from changing the size that selected it. Content contributes zero - on the
// default `content-box` that is `width: 0`, so padding and border survive. Only an `auto` axis is
// touched: this removes a dependency on content, it never overrides an authored length.
void apply_size_containment(YGNodeRef node, const style::ComputedStyle& style);

// Whether `style` is a query container that contains its inline axis, and whether its width is
// `auto`: a box that is stretched by its parent (a block child, a grid item) takes the width of its
// area instead of the zero `apply_size_containment` wrote, which only stands for a shrink-to-fit
// box.
[[nodiscard]] bool contains_inline_size(const style::ComputedStyle& style);
[[nodiscard]] bool has_auto_width(const style::ComputedStyle& style);

} // namespace tessera::ui::layout
