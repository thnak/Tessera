// SPDX-License-Identifier: MIT

// The headless capture driver (see the header): one persistent session, one click script, one
// paint per requested timestamp. Split from the CLI `main` so a test drives the same run the
// binary does, on the null backend, without a process.

#include "scene_canvas_motion.hpp"
#include "scene_canvas_session.hpp"
#include "scene_capture.hpp"
#include "scene_interaction.hpp"
#include "scene_platform.hpp"

#include <cmath>
#include <utility>

namespace tessera::compiler::codegen::cli {
namespace {

namespace rhi = tessera::rendering::rhi;

// Reads one painted target back through the RHI, the same synchronous readback
// `scene_frame_render()` uses (WebGPU has none, and says so instead of handing back zeros).
bool readback(rhi::Device& device, rhi::RenderTarget& target, rhi::Extent2D extent,
              SceneFrame& frame, std::string& error) {
    if (device.backend() == rhi::Backend::WebGpu) {
        error = "this backend cannot read pixels back synchronously";
        return false;
    }
    const std::size_t bytes =
        static_cast<std::size_t>(extent.width) * static_cast<std::size_t>(extent.height) * 4;
    rhi::BufferDesc desc;
    desc.size = bytes;
    desc.usage = rhi::BufferUsage::Readback;
    std::unique_ptr<rhi::Buffer> buffer = device.create_buffer(desc);
    std::unique_ptr<rhi::CommandList> copy = device.create_command_list();
    if (buffer == nullptr || copy == nullptr) {
        error = "the readback objects could not be created";
        return false;
    }
    try {
        copy->copy_target_to_buffer(target, *buffer);
        copy->submit();
        frame.width = extent.width;
        frame.height = extent.height;
        frame.rgba.resize(bytes);
        buffer->read(frame.rgba.data(), frame.rgba.size());
    } catch (const std::exception& failure) {
        error = std::string("readback failed: ") + failure.what();
        frame = SceneFrame{};
        return false;
    }
    return true;
}

} // namespace

bool capture_session_frame(CanvasSceneSession& session, rhi::Device& device, rhi::Extent2D extent,
                           const rhi::PipelineDesc& pipeline, PreviewTextStack* font, double now,
                           SceneFrame& frame, std::size_t& draw_calls, std::string& error) {
    rhi::RenderTargetDesc target_desc;
    target_desc.extent = extent;
    target_desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    target_desc.clear_color = scene_frame_clear_color();
    target_desc.load_op = rhi::LoadOp::Clear;
    target_desc.store_op = rhi::StoreOp::Store;
    std::unique_ptr<rhi::RenderTarget> target = device.create_render_target(target_desc);
    if (target == nullptr) {
        error = "capture: create_render_target returned null";
        return false;
    }
    // `animate(now)` feeds the timestamp difference to the driver's ManualClock, primes the style
    // baseline on its first tick and settles the frame the paint pass reads.
    (void)session.animate(now);
    (void)session.preview()->run_animation_handlers();
    const SceneFrameResult painted = session.paint(device, *target, target_desc, pipeline, font);
    if (!painted.error.empty()) {
        error = painted.error;
        return false;
    }
    draw_calls = painted.draw_calls;
    return readback(device, *target, extent, frame, error);
}

namespace {

// One capture run over an already-started session: the script, then one paint per time. Shared
// by the single-file and whole-project entry points so the two cannot drift in order or refusal.
CaptureRunResult capture_started(CanvasSceneSession& session, rhi::Device& device,
                                 rhi::Extent2D extent, const rhi::PipelineDesc& pipeline,
                                 PreviewTextStack* font, const std::vector<PreviewInputStep>& steps,
                                 const std::vector<double>& times_seconds) {
    CaptureRunResult result;
    result.built = session.started();
    if (!result.built) {
        result.error = session.error().empty() ? "the source produced no scene" : session.error();
        return result;
    }

    // Every click of the page's grammar, through the session's own router: the press finds its
    // node by automation id, so the script names nodes exactly as the snapshot document does.
    PlatformEventDriver platform;
    for (const PreviewInputStep& step : steps) {
        if (step.kind == "platform") {
            (void)platform.deliver(*session.preview(), step.platform);
        } else if (step.kind == "resource") {
            if (!step.resource_status) {
                (void)session.preview()->control_resource(step.resource);
            }
        } else {
            result.clicks.push_back(session.preview()->click(step.automation_id));
        }
    }

    // One paint per requested time.
    for (const double now : times_seconds) {
        SceneFrame frame;
        std::size_t draw_calls = 0;
        if (!capture_session_frame(session, device, extent, pipeline, font, now, frame, draw_calls,
                                   result.error)) {
            return result;
        }
        result.frames.push_back(std::move(frame));
        result.draw_calls.push_back(draw_calls);
    }
    result.animating = session.animating();
    return result;
}

// Validates the extent, the clock list and the script before any session exists, so a refused
// run paints nothing whichever entry point the caller took.
bool capture_inputs_ok(rhi::Extent2D extent, const std::vector<double>& times_seconds,
                       std::string_view script, std::vector<PreviewInputStep>& steps,
                       CaptureRunResult& result) {
    if (extent.width == 0 || extent.height == 0) {
        result.error = "capture: the target extent must be positive";
        return false;
    }
    // The clock script is data, validated before anything runs: a descending time would ask the
    // animation driver to run backwards, which its ManualClock cannot represent honestly.
    for (std::size_t i = 0; i < times_seconds.size(); ++i) {
        const double now = times_seconds[i];
        if (!std::isfinite(now) || now < 0.0 || (i > 0 && now < times_seconds[i - 1])) {
            result.error = "capture: times must be finite, non-negative and non-decreasing";
            return false;
        }
    }
    // The script grammar is the one `run_input_script` parses, so a malformed line is an error
    // here too rather than a silently shorter run.
    std::string parse_error;
    if (!parse_input_script(script, steps, parse_error)) {
        result.error = parse_error;
        return false;
    }
    return true;
}

CanvasSessionSource session_source(const ScenePreviewOptions& options, std::string_view component,
                                   PreviewTextStack* font) {
    CanvasSessionSource source;
    source.component = component;
    source.salt = options.salt;
    source.width = options.width;
    source.height = options.height;
    source.dpi_scale = options.dpi_scale;
    source.posture = options.posture;
    if (font != nullptr) {
        source.measurer = font->measurer();
    }
    return source;
}

} // namespace

CaptureRunResult capture_scene_run(std::string_view text, const ScenePreviewOptions& options,
                                   std::string_view component, rhi::Device& device,
                                   rhi::Extent2D extent, const rhi::PipelineDesc& pipeline,
                                   PreviewTextStack* font, std::string_view script,
                                   const std::vector<double>& times_seconds) {
    CaptureRunResult result;
    std::vector<PreviewInputStep> steps;
    if (!capture_inputs_ok(extent, times_seconds, script, steps, result)) {
        return result;
    }
    CanvasSceneSession session;
    CanvasSessionSource source = session_source(options, component, font);
    source.text = text;
    source.file = options.file;
    source.stylesheet = options.stylesheet;
    source.stylesheet_file = options.stylesheet_file;
    result.error = session.start(source);
    if (!result.error.empty()) {
        return result;
    }
    return capture_started(session, device, extent, pipeline, font, steps, times_seconds);
}

CaptureRunResult capture_scene_run(const ProjectInput& project, const ScenePreviewOptions& options,
                                   std::string_view component, rhi::Device& device,
                                   rhi::Extent2D extent, const rhi::PipelineDesc& pipeline,
                                   PreviewTextStack* font, std::string_view script,
                                   const std::vector<double>& times_seconds) {
    CaptureRunResult result;
    std::vector<PreviewInputStep> steps;
    if (!capture_inputs_ok(extent, times_seconds, script, steps, result)) {
        return result;
    }
    CanvasSceneSession session;
    const CanvasSessionSource source = session_source(options, component, font);
    result.error = session.start(project, source);
    if (!result.error.empty()) {
        return result;
    }
    return capture_started(session, device, extent, pipeline, font, steps, times_seconds);
}

} // namespace tessera::compiler::codegen::cli
