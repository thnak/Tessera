// SPDX-License-Identifier: MIT
//
// Helpers for the typed paint-only sample capture/blend path (ADR-085 slice 7), split out of
// interpolation.cpp for the source-size budget. Not a public header.
#pragma once

#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/syntax/parser.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::frame::paint_sample_detail {

[[nodiscard]] bool paint_only_property(style::PropertyId id) noexcept;
[[nodiscard]] bool paint_field_present(const style::SampledPaintValues& values,
                                       style::PropertyId id);
[[nodiscard]] bool raw_field_present(const style::SampledRawPaintValues& values,
                                     style::PropertyId id);
void extract_paint_value(const style::Declaration& declaration, style::PropertyId id,
                         style::SampledPaintValues& typed, style::SampledRawPaintValues& raw,
                         bool& have_typed, bool& have_raw);
[[nodiscard]] std::shared_ptr<const style::SampledPaintValues>
merge_paint_values(const std::shared_ptr<const style::SampledPaintValues>& base,
                   style::SampledPaintValues&& extra, bool have_extra);
[[nodiscard]] std::shared_ptr<const style::SampledRawPaintValues>
merge_raw_values(const std::shared_ptr<const style::SampledRawPaintValues>& base,
                 style::SampledRawPaintValues&& extra, bool have_extra);

} // namespace tessera::ui::frame::paint_sample_detail
