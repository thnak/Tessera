// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <string_view>

namespace tessera::ui {

// Whether a text payload wraps at its content box. A `Text` element and a multi-line `TextArea`
// wrap by default, as a browser's text and its `textarea` do under `white-space: normal` (ADR-063);
// a single-line `TextInput` does not (it scrolls horizontally). `PaintData::wrap` can still opt in
// any other carrier, and a computed `white-space: nowrap|pre` suppresses it at the use site. Layout
// and paint both ask this, so the line count layout measured is the one paint draws.
[[nodiscard]] inline bool paint_wraps(ElementKind element_kind, const PaintData& data) noexcept {
    return data.wrap == PaintWrap::Wrap || element_kind == ElementKind::Text ||
           element_kind == ElementKind::TextArea;
}

} // namespace tessera::ui
