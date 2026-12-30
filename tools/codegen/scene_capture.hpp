// SPDX-License-Identifier: MIT

#pragma once

#include "preview_text.hpp"
#include "scene_frame.hpp"
#include "scene_preview.hpp"
#include "scene_session.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

// Headless capture run over one persistent preview session (the design-time CLI's driver): the
// sibling of `scene_frame_render()` (one static frame, fresh evaluation) and of
// `run_input_script()` (clicks in, state cells out, nothing painted). This one keeps ONE
// `CanvasSceneSession` alive across a click script and a list of capture timestamps, so a capture
// can show what a click did, part-way through the animation it started, with no window, no wall
// clock and no browser: the timestamps ARE the clock (the session's `CanvasMotion` feeds their
// differences to a `ManualClock`, exactly as the studio page feeds `requestAnimationFrame`).
//
// Order is fixed and reported, never interleaved: the session starts, the animation driver
// primes at t=0, every scripted click runs, then each requested time advances the clock and paints
// one frame. A caller that needs a click between two captures runs the driver twice with the
// script prefix it wants first; the alternative (timestamps inside the script grammar) is a
// second script format, and this repo keeps one (`scene_interaction.hpp`).
namespace tessera::compiler::codegen::cli {

// What one capture run produced.
struct CaptureRunResult {
    // Non-empty when the run could not be produced (bad script, bad source, backend refusal).
    // Frames already painted stay in `frames`; a half-written run is reported, not hidden.
    std::string error;
    bool built = false; // the session evaluated and laid out a scene
    // One frame per requested capture time, in request order. Empty when the run failed before
    // the first capture.
    std::vector<SceneFrame> frames;
    std::vector<std::size_t> draw_calls; // per frame, parallel to `frames`
    // One entry per `click` step of the script, in script order (platform/resource steps are
    // driven through the same session but reported only by their effect on the frames).
    std::vector<PreviewClickResult> clicks;
    // Whether the animation driver still held a running animation after the last capture.
    bool animating = false;
};

class CanvasSceneSession;

// Paints the running tree of `session` as it stands at `now` seconds on the manual clock into a
// fresh target of `extent` and reads it back. False with `error` set when it cannot.
[[nodiscard]] bool capture_session_frame(CanvasSceneSession& session, rhi::Device& device,
                                         rhi::Extent2D extent, const rhi::PipelineDesc& pipeline,
                                         PreviewTextStack* font, double now, SceneFrame& frame,
                                         std::size_t& draw_calls, std::string& error);

// Runs `script` (the `scene_interaction.hpp` grammar; empty runs no steps) against one session
// over `text` under `options`, then paints one frame at each of `times_seconds` (ascending,
// >= 0; a descending or negative time is an error before anything runs).
//
// `extent` is the physical target; `options.width/height/dpi_scale` are the logical viewport the
// session lays out against, and the caller sizes `extent` as logical x DPI, as
// `scene_frame_render()`'s callers do. `font` is the loaded text stack or null (boxes only,
// counted in the frames' `text_skipped` upstream).
//
// Deterministic for a given (source, options, script, times, font bytes) on a deterministic
// device: the clock is the requested timestamps and nothing else reads a wall clock.
[[nodiscard]] CaptureRunResult
capture_scene_run(std::string_view text, const ScenePreviewOptions& options,
                  std::string_view component, rhi::Device& device, rhi::Extent2D extent,
                  const rhi::PipelineDesc& pipeline, PreviewTextStack* font,
                  std::string_view script, const std::vector<double>& times_seconds);

// The same run over a whole project (the folder loader's `ProjectInput`): the entry's component,
// the files it imports through relative and package specifiers, and the stylesheets they import.
// `options.file` and the stylesheet fields are not read -- the project names its own files, and
// the salt is the caller's (`app.namespace` from the loader, unless overridden).
[[nodiscard]] CaptureRunResult
capture_scene_run(const ProjectInput& project, const ScenePreviewOptions& options,
                  std::string_view component, rhi::Device& device, rhi::Extent2D extent,
                  const rhi::PipelineDesc& pipeline, PreviewTextStack* font,
                  std::string_view script, const std::vector<double>& times_seconds);

} // namespace tessera::compiler::codegen::cli
