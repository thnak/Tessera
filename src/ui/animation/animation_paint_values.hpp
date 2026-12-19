// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/foundation/value/clip_path_values.hpp"
#include "tessera/foundation/value/layer_geometry.hpp"

#include <optional>
#include <string>

// Typed interpolation and text formatting of the paint-only aggregate values (ADR-085 slice 7):
// box/text shadows, the background gradient list, and background layer geometry. The steady
// animation path interpolates the parsed records directly (no CSS text parse); the formatters
// produce the canonical CSS spelling the declaration text keeps for style overlays and tests,
// with the same precision contract the text interpolators had.
namespace tessera::ui::animation {

[[nodiscard]] std::optional<style::BoxShadowListValue>
interpolate_box_shadow_typed(const style::BoxShadowListValue& from,
                             const style::BoxShadowListValue& to, double t);
[[nodiscard]] std::optional<style::TextShadowListValue>
interpolate_text_shadow_typed(const style::TextShadowListValue& from,
                              const style::TextShadowListValue& to, double t);
[[nodiscard]] std::optional<style::BackgroundLayerList>
interpolate_background_image_typed(const style::BackgroundLayerList& from,
                                   const style::BackgroundLayerList& to, double t);
[[nodiscard]] std::optional<style::LayerSizeList>
interpolate_background_size_typed(const style::LayerSizeList& from, const style::LayerSizeList& to,
                                  double t);
[[nodiscard]] std::optional<style::LayerPositionList>
interpolate_background_position_typed(const style::LayerPositionList& from,
                                      const style::LayerPositionList& to, double t);

void format_box_shadow_typed_into(std::string& out, const style::BoxShadowListValue& value);
void format_text_shadow_typed_into(std::string& out, const style::TextShadowListValue& value);
void format_background_image_typed_into(std::string& out, const style::BackgroundLayerList& value);
void format_background_size_typed_into(std::string& out, const style::LayerSizeList& value);
void format_background_position_typed_into(std::string& out, const style::LayerPositionList& value);
void format_background_repeat_typed_into(std::string& out, const style::LayerRepeatList& value);

} // namespace tessera::ui::animation
