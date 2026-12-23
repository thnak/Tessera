// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/runtime/io_task_executor.hpp"
#include "tessera/ui/scale/aa_policy.hpp"
#include "tessera/ui/text/glyph_atlas.hpp"
#include "tessera/ui/text/text_shaper.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace tessera::ui::text {

// Turns shaped runs into atlas-textured quads through Batched2DRenderer.
//
// The renderer owns one glyph atlas per render-scale ladder step (`ScaleGlyphAtlas`) and draws
// from the atlas of the active `render_scale` (default 1.0). Page textures are keyed by (ladder
// step, page), so two steps never share a page. A ladder change releases only the step being
// left - its atlas entry and its page textures - and the next draw re-rasterizes that step on
// demand; the other steps are untouched. The render scale is a cache/rasterization key: draw()
// takes the CSS pixel size, rasterizes each glyph at `css_px * render_scale` device pixels, and
// places the quad back in CSS units, so layout, the pen and every advance stay in CSS pixels
// (display-aware-rendering.md sections 3.1). The rasterizer(s) must outlive the renderer.
class TextRenderer {
public:
    TextRenderer(rendering::rhi::Device& device, GlyphRasterizer& rasterizer,
                 GlyphAtlasConfig config = {});
    // A font stack: glyph `face` i is rasterized by `rasterizers[i]` (see FallbackShaper).
    TextRenderer(rendering::rhi::Device& device, std::vector<GlyphRasterizer*> rasterizers,
                 GlyphAtlasConfig config = {});
    ~TextRenderer();

    TextRenderer(const TextRenderer&) = delete;
    TextRenderer& operator=(const TextRenderer&) = delete;

    void begin_frame();

    // A build-time glyph page (glyph_page.hpp), borrowed for the life of the renderer. Each atlas
    // that matches it takes its glyphs before its first draw, so those rasterize nothing.
    void set_glyph_page(std::span<const std::uint8_t> page) noexcept;

    // Quantizes through scale::quantize_render_scale and switches the active atlas. Switching to
    // the step already active is a no-op, so no glyph is rebuilt; switching to a different step
    // drops the previous step's atlas and page textures. A DPI/monitor-change call, never a
    // frame-path call, and it belongs between frames: releasing a step while quads that reference
    // its pages are still batched would leave those quads with a dead texture.
    void set_render_scale(float render_scale);
    [[nodiscard]] float render_scale() const;

    // Moves to a new render-scale step without rasterizing on the UI thread (issue #948).
    // `set_render_scale` releases the old step and re-rasterizes every glyph the next draws need on
    // the UI thread (11 to 13 ms for 380 glyphs). This instead hands the active step's working set,
    // mapped to the new scale, to `executor` and keeps drawing the current step. Call
    // `poll_render_scale_step` once per frame between frames: when the worker is done it switches
    // to the new step with its glyphs already placed, so the first draw at the new scale misses
    // nothing it prewarmed. Anything not prewarmed is rasterized on demand as before.
    //
    // Returns whether the new step is now pending or already active: false when the executor
    // refused the task, in which case the caller may fall back to `set_render_scale`. A newer
    // request, `set_render_scale`, or a hinting or AA-mode change abandons a pending step. Nothing
    // here waits, and the worker uses its own FreeType face.
    bool begin_render_scale_step(float render_scale, runtime::IoTaskExecutor& executor);
    // True once the pending step was installed by this call (the active scale changed).
    bool poll_render_scale_step();
    [[nodiscard]] bool render_scale_step_pending() const;
    // Abandons a pending step (the worker stops at its next glyph). Teardown calls it before the
    // executor joins, so shutdown never waits out a full rasterization.
    void cancel_render_scale_step() noexcept;

    // `set_aa_policy` without the UI-thread rasterization (issue #993): when the policy moves to a
    // different render-scale step, the new step's glyphs (and its hinting, AA mode and subpixel
    // rule) are prepared on `executor` and all of it lands in `poll_render_scale_step`, so the old
    // policy keeps drawing until then. When the scale is unchanged the policy is applied directly,
    // exactly as `set_aa_policy` does (nothing to hide). False when the executor refused the
    // step; nothing changed then and the caller may fall back to `set_aa_policy`.
    bool begin_aa_policy_step(const scale::AaPolicy& policy, runtime::IoTaskExecutor& executor);

    // Applies the per-window AA policy (display-aware-rendering.md sections 3.2, 3.3 and 3.4): the
    // policy's render scale, its glyph hinting, whether glyph origins keep a quarter-pixel
    // fraction, and whether the atlas rasterizes LCD coverage. A hinting or AA-mode change releases
    // every atlas and page texture (their bitmaps are stale); everything else behaves like
    // set_render_scale(). Same timing rule: between frames only. The default state is the golden
    // policy (font hints, whole-pixel glyph origins, grayscale coverage), so a renderer that never
    // calls this draws exactly as before.
    //
    // `TextAaMode::LcdWhenEligible` selects LCD coverage for the whole atlas. Which runs composite
    // it is decided per run (`draw`'s `lcd`). An LCD atlas needs the renderer's LCD pipeline for
    // every glyph, because its pages hold coverage in RGB, which the ordinary pipeline would
    // multiply into the ink; the window therefore asks for LCD only where that pipeline exists.
    void set_aa_policy(const scale::AaPolicy& policy);
    [[nodiscard]] GlyphHinting hinting() const;
    [[nodiscard]] GlyphAaMode aa_mode() const;
    [[nodiscard]] bool subpixel_position() const;

    // Draws the run with its baseline at (x, baseline_y) and returns the pixel advance.
    // `pixel_size` is the run's size in CSS pixels: the bitmap is rasterized at `round(pixel_size *
    // render_scale)` device pixels and the quad is placed back in CSS units, so a caller's
    // coordinates and the returned advance never depend on the display scale.
    //
    // `lcd` says the run passed the paint pass's eligibility rule (`TextDraw::lcd`). It takes
    // effect only when the atlas rasterizes LCD coverage: each glyph with three coverage channels
    // then composites per channel. Every other glyph of an LCD atlas (an ineligible run, a glyph
    // FreeType rendered grayscale) draws through the same LCD pipeline reading alpha as one
    // coverage, and a color glyph takes the ordinary pipeline. On a grayscale atlas the run draws
    // exactly as before.
    float draw(rendering::gpu::Batched2DRenderer& renderer, const ShapedRun& run, float x,
               float baseline_y, std::uint16_t pixel_size, rendering::rhi::Color color,
               bool lcd = false);

    // The atlas of the active render-scale step. Always valid: construction creates the floor
    // step's atlas.
    [[nodiscard]] const GlyphAtlas& atlas() const;
    [[nodiscard]] GlyphAtlas& atlas();

    // Live page textures across every ladder step. Diagnostics/tests: a ladder change releases the
    // previous step's textures, so this drops before the next draw rebuilds them on demand.
    [[nodiscard]] std::uint32_t page_texture_count() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::ui::text
