// SPDX-License-Identifier: MIT
//
// Typed paint-only keyframe helpers (ADR-085 slice 7): endpoint population and typed interpolation
// of shadows, clip-path, background layers/geometry and discrete mask/filter values. Split out of
// keyframes.cpp for the source-size budget.
#pragma once

#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/ui/animation/keyframes.hpp"

#include <memory>
#include <string_view>
#include <vector>

namespace tessera::ui::animation::keyframes_paint {

struct PaintState {
    style::SampledPaintValues values;
    style::SampledRawPaintValues raw;
    bool has_typed = false;
    bool has_raw = false;
};

[[nodiscard]] bool paint_only_property(style::PropertyId id) noexcept;
void store_raw_paint(PaintState& state, style::PropertyId id, std::string_view text);
void store_typed_paint(PaintState& state, style::PropertyId id, style::SampledPaintValues values,
                       bool present);
[[nodiscard]] bool populate_endpoint_paint(PaintState& state,
                                           const style::Declaration& declaration);
void publish_paint(PaintState&& state, std::shared_ptr<const style::SampledPaintValues>* out_paint,
                   std::shared_ptr<const style::SampledRawPaintValues>* out_raw);
void populate_all_paint(PaintState& state, const std::vector<style::Declaration>& declarations);
[[nodiscard]] bool blend_typed_paint(PaintState& state, style::PropertyId id,
                                     const style::Declaration& from,
                                     const style::Declaration* target, double t,
                                     style::Declaration& sampled);

} // namespace tessera::ui::animation::keyframes_paint
