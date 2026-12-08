// SPDX-License-Identifier: MIT
//
// Annotation layout (docs/design/chart-annotations.md): turns options.annotations into shapes, text
// runs and image placements on the plot a built scene has. Pure: the same spec and scene give the
// same records, nothing is rasterized and no clock is read. Two steps because the words need a text
// backend and the scene is built before the text is known:
//
//  1. layout_chart_annotation_geometry: bands (inserted into scene.shapes under the marks, counted
//     in scene.static_shapes) and rules and point glyphs (scene.annotations.over, over the marks);
//  2. layout_chart_annotation_text: the label plates and words, free text and image placements
//     (scene.annotations.over / runs / images); a no-op without a backend, except for images.
//
// draw_chart_annotation_images composites the images into the retained image with integer-only
// bilinear sampling, so the bytes do not depend on the host.

#pragma once

#include "tessera/ui/chart/chart_annotations.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <cstdint>
#include <span>
#include <string>

namespace tessera::ui::chart {

void layout_chart_annotation_geometry(OptionsChartScene& scene, const ChartSpec& spec,
                                      const OptionsChartPalette& palette);

void layout_chart_annotation_text(OptionsChartScene& scene, const ChartSpec& spec,
                                  const ChartTextContext& text);

// Source-over of each image into `pixels` (straight-alpha RGBA8, width x height, tightly packed),
// clipped to the image.
void draw_chart_annotation_images(std::span<std::uint8_t> pixels, std::uint32_t width,
                                  std::uint32_t height,
                                  std::span<const ChartAnnotationImageDraw> images);

// The annotations as a sentence for the accessibility description ("Annotations: line at 50
// (Target); range 20 to 30 (Safe); ..."); empty when there are none.
[[nodiscard]] std::string describe_chart_annotations(const ChartSpec& spec);

} // namespace tessera::ui::chart
