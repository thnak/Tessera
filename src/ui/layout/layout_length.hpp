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

#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/style/cascade.hpp"
#include "tessera/ui/style/style_value.hpp"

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

// The computed value of `name`, or null when the property was not declared.
[[nodiscard]] style::StyleValue computed_property(const style::ComputedStyle& style,
                                                  const char* name);

// Reads a registered length property from the typed style delta when it is settled (ADR-085 slice
// 4), falling back to `parse_length` for holes (var(), relative/container units) and hand-built
// styles. `nullopt` means the property is absent (an empty logical longhand).
[[nodiscard]] std::optional<Length> typed_length(const style::ComputedStyle& style,
                                                 const char* name, const LayoutViewport& viewport);

// Parses `text` as a length in the CSS units layout supports: `px`, `%`, `auto`, `em`/`rem`
// (against the viewport's font size), the viewport units the shared table names (issue #691), and
// the container-query units `cqw`/`cqh`/`cqi`/`cqb`/`cqmin`/`cqmax` against
// `viewport.container`. Anything else is `Invalid`; so is a `cq*` unit with no eligible ancestor
// container (or a block-axis unit on an `inline-size` container), which makes the declaration
// behave as unset - never a viewport fallback.
[[nodiscard]] Length parse_length(std::string_view text, const LayoutViewport& viewport);

// How many times, on this thread, `parse_length` resolved a viewport unit (`vw`, `vh`, `vmin`,
// ...), the only way a length reads the viewport size. A caller that applies a style compares the
// count before and after to learn whether that style depends on the viewport.
[[nodiscard]] std::uint64_t viewport_unit_reads() noexcept;

// CSS size containment (issue #700): a query container whose `container-type` contains an axis
// sizes that axis from itself, not from its descendants, which keeps a self-referencing
// `@container` rule from changing the size that selected it. Content contributes zero - on the
// default `content-box` that is `width: 0`, so padding and border survive. Only an `auto` axis is
// touched: this removes a dependency on content, it never overrides an authored length.
void apply_size_containment(YGNodeRef node, const style::ComputedStyle& style,
                            style::StyleValue box_sizing);

// Whether `style` is a query container that contains its inline axis, and whether its width is
// `auto`: a box that is stretched by its parent (a block child, a grid item) takes the width of its
// area instead of the zero `apply_size_containment` wrote, which only stands for a shrink-to-fit
// box.
[[nodiscard]] bool contains_inline_size(const style::ComputedStyle& style);
[[nodiscard]] bool has_auto_width(const style::ComputedStyle& style);

} // namespace tessera::ui::layout
