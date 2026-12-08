# Chart annotations

Status: implemented for the options chart. `options.annotations` (`chart_annotations.hpp`), layout in
`chart_annotation_layout.hpp`. Design reference only; see the provenance rules in
[`chart-apexcharts-parity.md`](chart-apexcharts-parity.md#8-licensing-and-provenance).

## 1. Kinds and coordinates

| Kind | Field | Position |
| --- | --- | --- |
| y line | `y_lines` | a value on the value axis (the left axis, or the bottom axis of a horizontal bar chart) |
| x line | `x_lines` | a category position, or the x value of a scatter or bubble chart |
| y band | `y_bands` | `from` and `to` on the value axis, clipped to it |
| x band | `x_bands` | `from` and `to` as x positions |
| point | `points` | x (or `category`) and y, a marker shape and size |
| text | `texts` | logical pixels from the top-left of the chart, scaled by the device scale |
| image | `images` | logical pixels, scaled to `width` x `height` |

A category position is an index: 0 is the centre of the first category, 1.5 is between the second and
third; a non-empty `category` names the band and wins. An annotation outside the axis range is not drawn
(a band is clipped), an unknown category is skipped. At most 64 of each kind are laid out
(`TESSERA_CHART_ANNOTATION_COUNT` warns). Validation `TESSERA_CHART_ANNOTATION` covers non-finite positions,
widths, opacity, label and font sizes and image pixels that do not match their size.

## 2. Layout and drawing

`layout_chart_annotation_geometry` runs inside the scene build: bands are inserted into the scene's static
shapes between the grid and the marks (so a band is under the bars and stays in every animation frame),
rules and point glyphs go to `scene.annotations.over`, drawn after the marks. A rule is a thin rectangle
cut into dashes by `dash_array` (the CPU seam has no dash style). `layout_chart_annotation_text` adds, when
a text backend exists, the label plates (the theme's surface colour) and runs, free text, and the image
placements (images need no backend). Labels stay inside the plot: a label that would leave it is moved
in, a point label flips to the left of its point near the right edge, a label above a line near the top
sits below it.

Images are RGBA8 the host decoded through the image path (the decoder an `<img>` uses), at most
2048 x 2048, composited with integer-only bilinear sampling and straight-alpha source-over into the
retained image, so the bytes do not depend on the host. The chart stays free of codecs.

The theme decides the colours (light and dark): lines use the text colour, bands the accent at 14%, plates
the surface colour; every colour can be set.

## 3. Accessibility

`describe_options_chart` ends with `Annotations: line at 15 (Target); range 0 to 8; point 3, 5 (Low);
note: ...; image (Logo).` so a screen reader gets what the picture adds.

## 4. Tests

`chart_annotations` (lines, bands, orientations, scatter, labels, images, wiring, description,
validation) and the pixels in `chart_states_golden` (`annotations_light`, `annotations_dark`).
