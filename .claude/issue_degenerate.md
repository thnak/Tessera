Found by the #685 comparison corpus (tests/gpu/batched2d/path_raster_corpus.hpp, tolerance table in ADR-071). Both only occur when a `GpuPathShape` is built directly: `gpu_scene_from_shapes` drops repeated points, so the production path never produces these inputs today.

## 1. Zero-length segment inside a polyline loses its miter tip
Scene `degenerate_zero_length_mid` (points A, B, B, C). The GPU stroke drops the join at B; ThorVG draws the miter tip. 32 pixels differ by up to 255.

## 2. Lone zero-length segment with a round or square cap draws no dot
Scene `degenerate_zero_length_dot`. SVG and ThorVG draw a dot (round) or square; the GPU draws nothing. 368 pixels differ by up to 255.

## Done when
- Both scenes match ThorVG within the normal stroke tolerance and their rows in the ADR-071 tolerance table are tightened.
- Lavapipe goldens for the two scenes are regenerated and reviewed.
- Either the encoder (src/rendering/path/gpu_path_encoder.cpp) handles the degenerate input, or it is documented as a precondition and asserted.

Not a defect: `fill_rect_fractional` differs because ThorVG snaps axis-aligned rectangles to whole pixels.

Related: #685, ADR-071.