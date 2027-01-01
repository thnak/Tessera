// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/app/host.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui {
class Node;
class UpdateScheduler;
} // namespace tessera::ui

namespace tessera::ui::assets {
class AssetBundle;
class ComposedAssetBundle;
} // namespace tessera::ui::assets

namespace tessera::ui::text {
class TextMeasurer;
} // namespace tessera::ui::text

namespace tessera::rendering::path {
class PathRasterizer;
} // namespace tessera::rendering::path

namespace tessera::rendering::rhi {
class Device;
} // namespace tessera::rendering::rhi

// The windowless one-frame capture of the window path, split from window.hpp to keep that header
// inside the file-size limit; `window.hpp` includes it.
namespace tessera::app {

// The behavior hooks bound for the length of a capture (`capture_behaviors.hpp`).
class CaptureBinding {
public:
    virtual ~CaptureBinding() = default;
    // The rig's per-frame clock, called before each frame as the window calls its frame tick hook.
    virtual void frame_tick(double now_s) = 0;
};

// The most extra frames `capture_frame` runs while state changes are still queued (a measured size
// that renders a node which is measured in turn). A scene that never settles is captured as it is.
inline constexpr int kCaptureSettleFrames = 8;

struct CaptureOptions {
    std::uint32_t width = 380;
    std::uint32_t height = 260;
    float dpi_scale = 1.0f;
    std::string font_path;
    std::vector<std::string> extra_font_paths;            // as WindowOptions
    std::vector<std::span<const std::uint8_t>> font_data; // as WindowOptions; replaces the paths
    std::shared_ptr<const ui::text::TextMeasurer> text_measurer;
    // Optional update scheduler (generated components flush their state changes at its flush).
    ui::UpdateScheduler* scheduler = nullptr;
    // Runs once on the freshly built host, before the first frame: where a tool installs the
    // embedded stylesheets and theme asset or activates a theme (`AppHost::set_theme`).
    std::function<void(AppHost&)> configure_host;
    // Binds the app's behavior hooks (`useElementSize`, `useOverflow`, `onSizeChange`, ...) for the
    // capture, after `configure_host`; the binding dies before `before_teardown`. Set it with
    // `capture_behaviors(options, app)` of `capture_behaviors.hpp`: without it a component that
    // measures itself is captured with sizes of 0x0. State it changes needs `scheduler`.
    std::function<std::unique_ptr<CaptureBinding>(AppHost&)> bind_behaviors;
    // Runs once after the captured frame, while the host is still alive: where a tool unmounts what
    // borrowed the host (an overlay page whose bindings close their entries on it).
    std::function<void(AppHost&)> before_teardown;
    // Lends the capture rig's own device and CPU path rasterizer before the first frame, where a
    // tool attaches content that owns RHI textures on that device (a `ChartSurface` in a reserved
    // box). Both borrows live exactly as long as the capture; the tool's content must be torn down
    // in `before_teardown`. Null leaves the rig's device unshared, as before.
    std::function<void(rendering::rhi::Device&, rendering::path::PathRasterizer&)> lend_device;
    // The embedded assets a `Path` / SVG node names, as in `WindowOptions`. Borrowed. A capture
    // rasterizes on ThorVG only, so its pixels stay the deterministic golden bytes.
    const ui::assets::AssetBundle* vector_assets = nullptr;
    const ui::assets::ComposedAssetBundle* vector_bundles = nullptr;
    // As in WindowOptions: build the path texture cache for draw_path even without a bundle.
    bool path_resources = false;
    // The embedded raster images an `Image` node's `src` names (#1299), as in `WindowOptions`.
    // Borrowed. The CPU decode path is deterministic, so its pixels are golden bytes.
    const ui::assets::AssetBundle* image_assets = nullptr;
    // When positive, the host steps this span in 60 Hz frames after `prepare`'s change, so
    // transitions and CSS keyframe animations it started are captured part-way through, sampled
    // at the same accumulated time a window loop would show (manual clock: exact, issue #1744).
    // Zero: no extra frames.
    double advance_seconds = 0.0;
};

struct CapturedFrame {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    // Tightly packed 8-bit pixels, one row after another, origin at the top-left. RGBA order unless
    // `bgra` is set.
    std::vector<std::uint8_t> rgba;
    // True when the pixels are B, G, R, A: WindowHost::capture_frame_target keeps the frame
    // target's own channel order, which follows the swapchain format the driver chose (BGRA on most
    // desktop drivers, RGBA on some).
    bool bgra = false;
};

// Windowless one-frame capture through the window's AppHost + Batched2DSink + Vulkan path.
// `prepare` runs after the first layout frame (bounds and hit testing valid), before the captured
// frame; tools use it to click. Returns nullopt without a Vulkan device (a documented skip).
std::optional<CapturedFrame> capture_frame(ui::Node& root, ui::style::CompiledStyleSheet sheet,
                                           const CaptureOptions& options,
                                           const std::function<void()>& prepare = {});

// The re-resolvable form (issue #1251): a media-independent `PreparedStyleSheet`
// (`ui::style::prepare_stylesheet(css)`) is resolved against the capture's own size and DPI scale,
// so a viewport `@media` rule answers for the captured rectangle instead of the default 1280x720 a
// `CompiledStyleSheet` was frozen against. Taken by const reference and copied by the host.
std::optional<CapturedFrame> capture_frame(ui::Node& root,
                                           const ui::style::PreparedStyleSheet& sheet,
                                           const CaptureOptions& options,
                                           const std::function<void()>& prepare = {});

// CSS text form: prepare + resolve in one call, for a tool that holds the source and not a sheet.
std::optional<CapturedFrame> capture_frame(ui::Node& root, std::string_view css,
                                           const CaptureOptions& options,
                                           const std::function<void()>& prepare = {});

// A fixed-step frame sequence through the same path (the manual clock makes it exact): the scene
// is laid out once, then for each of `frames` frames `before_frame(index)` runs (change state, as
// `prepare` does), the host advances `frame_seconds`, and the painted frame goes to `on_frame`.
// Returns the frame count, or nullopt without a Vulkan device. Used to render demo videos.
std::optional<std::uint32_t>
capture_sequence(ui::Node& root, ui::style::CompiledStyleSheet sheet, const CaptureOptions& options,
                 std::uint32_t frames, double frame_seconds,
                 const std::function<void(std::uint32_t)>& before_frame,
                 const std::function<void(const CapturedFrame&)>& on_frame);

// The re-resolvable form, as `capture_frame` above: `@media` resolves against the capture size.
std::optional<std::uint32_t>
capture_sequence(ui::Node& root, const ui::style::PreparedStyleSheet& sheet,
                 const CaptureOptions& options, std::uint32_t frames, double frame_seconds,
                 const std::function<void(std::uint32_t)>& before_frame,
                 const std::function<void(const CapturedFrame&)>& on_frame);

// CSS text form: prepare + resolve in one call.
std::optional<std::uint32_t>
capture_sequence(ui::Node& root, std::string_view css, const CaptureOptions& options,
                 std::uint32_t frames, double frame_seconds,
                 const std::function<void(std::uint32_t)>& before_frame,
                 const std::function<void(const CapturedFrame&)>& on_frame);

} // namespace tessera::app
