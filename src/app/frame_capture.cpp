// SPDX-License-Identifier: MIT

#include "tessera/app/window.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/path_raster_pipeline.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"
#include "window_image.hpp"
#include "window_internal.hpp"
#include "window_vector.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::app {
namespace {

namespace rhi = tessera::rendering::rhi;

rhi::Extent2D physical_extent(const CaptureOptions& options) {
    if (options.width == 0 || options.height == 0) {
        throw std::invalid_argument("capture_frame: width and height must be positive");
    }
    if (!std::isfinite(options.dpi_scale) || options.dpi_scale <= 0.0f) {
        throw std::invalid_argument("capture_frame: dpi scale must be finite and positive");
    }
    const auto scaled = [](std::uint32_t logical, float dpi) {
        return static_cast<std::uint32_t>(std::ceil(static_cast<float>(logical) * dpi));
    };
    return rhi::Extent2D{scaled(options.width, options.dpi_scale),
                         scaled(options.height, options.dpi_scale)};
}

} // namespace

namespace {

using Grab = std::function<CapturedFrame()>;

// One frame of the rig: the behaviors' clock first, then the host, in a window's order.
class Frames {
public:
    Frames(AppHost& host, CaptureBinding* behaviors)
        : host_(host),
          behaviors_(behaviors) {}

    void step(double dt, double alpha = 0.0) {
        now_s_ += dt;
        if (behaviors_ != nullptr) {
            behaviors_->frame_tick(now_s_);
        }
        (void)host_.begin_frame(dt, alpha);
    }

private:
    AppHost& host_;
    CaptureBinding* behaviors_;
    double now_s_ = 0.0;
};

using Drive = std::function<void(AppHost&, Frames&, const Grab&)>;

// The sheet as handed to the capture: frozen when compiled, re-resolvable when prepared (issue
// #1251). The public overloads funnel into this one shape so the rig below is written once.
using CaptureSheet = std::variant<ui::style::CompiledStyleSheet, ui::style::PreparedStyleSheet>;

// Builds the offscreen rig (device, renderers, host on a manual clock) once and hands `drive` the
// host and a `grab` that paints the current scene and reads it back. False without a Vulkan device.
bool run_capture(ui::Node& root, CaptureSheet sheet, const CaptureOptions& options,
                 const Drive& drive) {
    const rhi::Extent2D extent = physical_extent(options);
    auto device = detail::create_device();
    if (device == nullptr) {
        return false;
    }

    const rhi::TextureFormat format = rhi::TextureFormat::R8G8B8A8Unorm;
    auto pipeline = detail::create_pipeline(*device, format);
    // The capture target is offscreen, so a glass scene composites here exactly as it does in the
    // window driver; the pipelines are created for the same format as the 2D one.
    detail::GlassPipelines glass = detail::create_glass_pipelines(*device, format);
    auto white = detail::create_white(*device);
    rendering::gpu::Batched2DRenderer renderer(
        *device, *pipeline, *white, rendering::gpu::Batched2DConfig{4096, true, false},
        rendering::gpu::GlassPipelines{glass.blur.get(), glass.composite.get(), glass.mask.get(),
                                       glass.mask_out.get(), glass.mask_xor.get(),
                                       glass.blend.get()});
    detail::TextStack text(*device, options.font_path, options.extra_font_paths, true,
                           options.font_data);
    detail::VectorStack vectors(*device, format, options.vector_assets, options.vector_bundles,
                                rendering::vulkan::path_raster_pipeline_descs(), false,
                                options.path_resources);
    detail::ImageStack images(*device, format, options.image_assets);
    ui::paint::Batched2DSink sink(
        renderer, text.renderer.get(), text.shaper.get(),
        vectors.available() ? vectors.config(options.dpi_scale) : ui::paint::VectorPaintConfig{},
        images.available() ? images.config(options.dpi_scale) : ui::paint::ImagePaintConfig{});

    runtime::ManualClock clock;
    runtime::RuntimeLoop loop(clock);
    HostConfig config;
    config.width = static_cast<float>(options.width);
    config.height = static_cast<float>(options.height);
    config.dpi_scale = options.dpi_scale;
    config.text_measurer = detail::layout_measurer(options.text_measurer, text);
    // The prepared form resolves against THIS capture's size and DPI scale (issue #1251), through
    // the host's prepared constructor: `@media` answers for the captured rectangle, not whatever
    // context a compiled sheet froze. The compiled form keeps its own answer, unchanged.
    std::unique_ptr<AppHost> host_ptr;
    if (const auto* prepared = std::get_if<ui::style::PreparedStyleSheet>(&sheet)) {
        host_ptr = std::make_unique<AppHost>(root, *prepared, loop, config);
    } else {
        host_ptr = std::make_unique<AppHost>(
            root, std::move(std::get<ui::style::CompiledStyleSheet>(sheet)), loop, config);
    }
    AppHost& host = *host_ptr;
    if (options.scheduler != nullptr) {
        host.set_update_scheduler(options.scheduler);
    }
    if (options.configure_host) {
        options.configure_host(host);
    }
    // After `configure_host`, where an app mounts; before the first frame, as a window binds
    // before its first. Declared after the host so it detaches first.
    std::unique_ptr<CaptureBinding> behaviors;
    if (options.bind_behaviors) {
        behaviors = options.bind_behaviors(host);
    }
    if (options.lend_device) {
        // The lent rasterizer shares the vector stack's ThorVG bytes when the stack drew one;
        // otherwise the capture makes its own. Either way the capture stays on the CPU
        // rasterizer, so lent chart pixels are golden bytes like every other capture pixel.
        rendering::path::PathRasterizer* lent = vectors.rasterizer();
        std::unique_ptr<rendering::path::PathRasterizer> owned;
        if (lent == nullptr) {
            owned = rendering::path::make_path_rasterizer(rendering::path::PathBackend::thorvg);
            lent = owned.get();
        }
        if (lent != nullptr) {
            options.lend_device(*device, *lent);
        }
    }

    const rhi::RenderTargetDesc desc = detail::target_desc(extent, format);
    auto target = device->create_render_target(desc);
    const Grab grab = [&]() {
        auto commands = device->create_command_list();
        renderer.begin(*commands, *target, desc);
        sink.begin_text_frame();
        // The captured frame paints through the same face layout measured with (issue #314);
        // capturing against the stub line boxes is what made the gallery goldens show a 1-3px
        // shortfall.
        ui::paint::PaintContext paint_context;
        paint_context.text_metrics_source = text.paint_metrics.get();
        host.paint_scene(sink, paint_context);
        renderer.end();
        commands->submit();

        const std::size_t bytes =
            static_cast<std::size_t>(extent.width) * static_cast<std::size_t>(extent.height) * 4;
        rhi::BufferDesc readback_desc;
        readback_desc.size = bytes;
        readback_desc.usage = rhi::BufferUsage::Readback;
        auto readback = device->create_buffer(readback_desc);
        auto copy = device->create_command_list();
        copy->copy_target_to_buffer(*target, *readback);
        copy->submit();

        CapturedFrame frame;
        frame.width = extent.width;
        frame.height = extent.height;
        frame.rgba.resize(bytes);
        readback->read(frame.rgba.data(), frame.rgba.size());
        // The read waited for the frame, so nothing samples what it evicted.
        images.release_retired();
        return frame;
    };
    Frames frames(host, behaviors.get());
    drive(host, frames, grab);
    behaviors.reset();
    if (options.before_teardown) {
        options.before_teardown(host);
    }
    return true;
}

// The one-frame drive behind every `capture_frame` overload: run three frames (layout, then the
// `prepare` change applied, then one settle frame), run any requested advance in 60 Hz steps as a
// real loop would, settle what is still queued (at most `kCaptureSettleFrames`), and grab. The
// sheet arrives as the variant the overloads selected.
std::optional<CapturedFrame> capture_one(ui::Node& root, CaptureSheet sheet,
                                         const CaptureOptions& options,
                                         const std::function<void()>& prepare) {
    std::optional<CapturedFrame> result;
    const bool ran = run_capture(
        root, std::move(sheet), options, [&](AppHost&, Frames& frames, const Grab& grab) {
            // First frame lays the scene out so `prepare` can hit-test or change state; the second
            // frame applies that state (scheduler flush, style, layout); the third settles what the
            // second queued - a deferred handler update lands its child prop writes on the next
            // flush, and those writes restyle in the frame after - before the captured paint. A
            // real loop runs all three before anything is presented.
            frames.step(0.0);
            if (prepare) {
                prepare();
            }
            frames.step(0.0, 1.0);
            frames.step(0.0, 1.0);
            // A real loop runs animations in 60 Hz frames; one frame as long as the whole advance
            // would not show what a window shows, so the advance is cut into frames of that size.
            double remaining = options.advance_seconds;
            while (remaining > 1e-9) {
                const double step = std::min(remaining, 1.0 / 60.0);
                frames.step(step, 1.0);
                remaining -= step;
            }
            for (int settle = 0; settle < kCaptureSettleFrames && options.scheduler != nullptr &&
                                 options.scheduler->pending();
                 ++settle) {
                frames.step(0.0, 1.0);
            }
            result = grab();
        });
    return ran ? result : std::nullopt;
}

// The sequence drive behind every `capture_sequence` overload: a layout frame, then per step the
// caller's `before_frame`, one advance and one grab.
std::optional<std::uint32_t>
capture_many(ui::Node& root, CaptureSheet sheet, const CaptureOptions& options,
             std::uint32_t frames, double frame_seconds,
             const std::function<void(std::uint32_t)>& before_frame,
             const std::function<void(const CapturedFrame&)>& on_frame) {
    if (!(frame_seconds > 0.0)) {
        throw std::invalid_argument("capture_sequence: frame_seconds must be positive");
    }
    std::uint32_t produced = 0;
    const bool ran =
        run_capture(root, std::move(sheet), options, [&](AppHost&, Frames& rig, const Grab& grab) {
            rig.step(0.0); // lays the scene out so `before_frame` can hit-test
            for (std::uint32_t index = 0; index < frames; ++index) {
                if (before_frame) {
                    before_frame(index);
                }
                rig.step(frame_seconds, 1.0);
                const CapturedFrame frame = grab();
                if (on_frame) {
                    on_frame(frame);
                }
                ++produced;
            }
        });
    return ran ? std::optional<std::uint32_t>(produced) : std::nullopt;
}

} // namespace

std::optional<CapturedFrame> capture_frame(ui::Node& root, ui::style::CompiledStyleSheet sheet,
                                           const CaptureOptions& options,
                                           const std::function<void()>& prepare) {
    return capture_one(root, CaptureSheet{std::move(sheet)}, options, prepare);
}

std::optional<CapturedFrame> capture_frame(ui::Node& root,
                                           const ui::style::PreparedStyleSheet& sheet,
                                           const CaptureOptions& options,
                                           const std::function<void()>& prepare) {
    return capture_one(root, CaptureSheet{sheet}, options, prepare);
}

std::optional<CapturedFrame> capture_frame(ui::Node& root, std::string_view css,
                                           const CaptureOptions& options,
                                           const std::function<void()>& prepare) {
    return capture_one(root, CaptureSheet{ui::style::prepare_stylesheet(css)}, options, prepare);
}

std::optional<std::uint32_t>
capture_sequence(ui::Node& root, ui::style::CompiledStyleSheet sheet, const CaptureOptions& options,
                 std::uint32_t frames, double frame_seconds,
                 const std::function<void(std::uint32_t)>& before_frame,
                 const std::function<void(const CapturedFrame&)>& on_frame) {
    return capture_many(root, CaptureSheet{std::move(sheet)}, options, frames, frame_seconds,
                        before_frame, on_frame);
}

std::optional<std::uint32_t>
capture_sequence(ui::Node& root, const ui::style::PreparedStyleSheet& sheet,
                 const CaptureOptions& options, std::uint32_t frames, double frame_seconds,
                 const std::function<void(std::uint32_t)>& before_frame,
                 const std::function<void(const CapturedFrame&)>& on_frame) {
    return capture_many(root, CaptureSheet{sheet}, options, frames, frame_seconds, before_frame,
                        on_frame);
}

std::optional<std::uint32_t>
capture_sequence(ui::Node& root, std::string_view css, const CaptureOptions& options,
                 std::uint32_t frames, double frame_seconds,
                 const std::function<void(std::uint32_t)>& before_frame,
                 const std::function<void(const CapturedFrame&)>& on_frame) {
    return capture_many(root, CaptureSheet{ui::style::prepare_stylesheet(css)}, options, frames,
                        frame_seconds, before_frame, on_frame);
}

} // namespace tessera::app
