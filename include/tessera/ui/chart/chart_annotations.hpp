// SPDX-License-Identifier: MIT
//
// Annotations of an options chart (options.annotations, docs/design/chart-annotations.md): a line
// at a y value or at an x position, a shaded range band along either axis, a marked point, free
// text and an image. Plain data like the rest of ChartOptions, plus the drawable the layout
// (chart_annotation_layout.hpp) produces.
//
// Coordinates are in the data space of the chart, so an annotation follows the scale it annotates:
//   y     a value on the value axis (the left axis, or the bottom axis of a horizontal bar chart);
//   x     a category position (0 is the centre of the first category, 1.5 is between the second
//         and third), or the x value of a scatter or bubble chart. A non-empty `category` names
//         the band instead and wins over `x`.
//   text and image placement is in logical pixels from the top-left of the chart (scaled by the
//   device scale), not data coordinates.
// An annotation outside the axis range is not drawn (a band is clipped to it). The images are
// RGBA8 pixels the host decoded through the image path (the same decoder an <img> uses), so the
// chart stays free of codecs.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/chart/chart_shape.hpp"
#include "tessera/ui/chart/chart_text.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::chart {

// At most this many annotations of each kind are laid out; validation reports the rest.
inline constexpr std::size_t kMaxChartAnnotationsPerKind = 64;
// Annotation images are bounded like any decoded image the chart composites.
inline constexpr std::uint32_t kMaxChartAnnotationImageSide = 2048;

enum class ChartAnnotationAlign : std::uint8_t { Start, Center, End };

// The words attached to an annotation. Empty text draws nothing. `background` puts a rounded
// plate of the theme's surface colour behind the words so they stay legible over marks.
struct ChartAnnotationLabel {
    std::string text;
    float font_size = 11.0f;
    ChartAnnotationAlign align = ChartAnnotationAlign::End; // along the annotation
    std::optional<rendering::path::Rgba8> color;            // unset follows the theme
    bool background = true;
};

// A rule across the plot at a value (y) or position (x). `width` is the rule thickness in pixels,
// `dash_array` the on/off lengths (empty is solid).
struct ChartLineAnnotation {
    double at = 0.0;
    std::string category; // x lines of a category chart only
    std::optional<rendering::path::Rgba8> color;
    float width = 1.5f;
    std::vector<float> dash_array;
    ChartAnnotationLabel label;
};

// A shaded band between two values (y) or positions (x).
struct ChartBandAnnotation {
    double from = 0.0;
    double to = 0.0;
    std::optional<rendering::path::Rgba8> color;
    float opacity = 0.14f;
    ChartAnnotationLabel label;
};

struct ChartPointAnnotation {
    double x = 0.0;
    std::string category;
    double y = 0.0;
    ChartMarkerShape shape = ChartMarkerShape::Circle;
    float size = 5.0f; // half extent in pixels
    std::optional<rendering::path::Rgba8> color;
    ChartAnnotationLabel label;
};

struct ChartTextAnnotation {
    std::string text;
    float x = 0.0f; // logical pixels, the anchor on the baseline
    float y = 0.0f;
    float font_size = 12.0f;
    ChartAnnotationAlign align = ChartAnnotationAlign::Start;
    std::optional<rendering::path::Rgba8> color;
};

// Straight-alpha RGBA8, tightly packed, width * height * 4 bytes.
struct ChartAnnotationBitmap {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;
};

// An image placed in the chart (logical pixels, top-left), scaled to width x height with bilinear
// sampling. `alt` is the text alternative the accessibility description carries.
struct ChartImageAnnotation {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    std::shared_ptr<const ChartAnnotationBitmap> bitmap;
    std::string alt;
};

struct ChartAnnotations {
    std::vector<ChartLineAnnotation> y_lines;
    std::vector<ChartLineAnnotation> x_lines;
    std::vector<ChartBandAnnotation> y_bands;
    std::vector<ChartBandAnnotation> x_bands;
    std::vector<ChartPointAnnotation> points;
    std::vector<ChartTextAnnotation> texts;
    std::vector<ChartImageAnnotation> images;

    [[nodiscard]] bool empty() const noexcept {
        return y_lines.empty() && x_lines.empty() && y_bands.empty() && x_bands.empty() &&
               points.empty() && texts.empty() && images.empty();
    }
};

struct ChartAnnotationImageDraw {
    rendering::rhi::Rect dest; // raster pixels
    std::shared_ptr<const ChartAnnotationBitmap> bitmap;
};

// What the layout produced. `over` (rules, point glyphs, label plates) is drawn after the marks;
// the bands are inserted into the scene's static shapes (under the marks) and so are not here.
// `runs` is the text, drawn with the other chart text; `images` are composited after `over`.
struct ChartAnnotationDraw {
    std::vector<rendering::path::PathShape> over;
    std::vector<ChartTextRun> runs;
    std::vector<ChartAnnotationImageDraw> images;
    [[nodiscard]] bool empty() const noexcept {
        return over.empty() && runs.empty() && images.empty();
    }
};

} // namespace tessera::ui::chart
