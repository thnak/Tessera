// SPDX-License-Identifier: MIT
//
// Private helpers shared by the app-window runner and the windowless frame capture: Vulkan device
// creation, the 2D pipeline/white texture, and the font/text stack a Batched2DSink needs. Not a
// public header: ui/app code sees WindowHost/capture_frame instead.

#pragma once

#include "tessera/app/idle_policy.hpp"
#include "tessera/hal/window.hpp"
#if defined(TESSERA_HAS_D3D11)
#include "tessera/rendering/d3d11/d3d11_device.hpp"
#endif
#if defined(TESSERA_HAS_D3D12)
#include "tessera/rendering/d3d12/d3d12_device.hpp"
#endif
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/blend_composite_pipeline.hpp"
#include "tessera/rendering/vulkan/glass_blur_pipeline.hpp"
#include "tessera/rendering/vulkan/view_transition_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/worker_io_executor.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/font_text_measurer.hpp"
#include "tessera/ui/text/glyph_raster.hpp"
#include "tessera/ui/text/text_renderer.hpp"
#include "tessera/ui/text/weighted_shaper.hpp"
#include "text_stack.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace tessera::app {
class WindowDevice;
} // namespace tessera::app

namespace tessera::app::detail {

namespace rhi = tessera::rendering::rhi;

// Prefetch on reactivation (#1859, ADR-147 decision 4): warms the group's hot embedded asset
// ranges (the image bundle's static blob and the text stack's font buffers) on its background I/O
// lanes. Defined in window_prefetch.cpp so the resume path needs neither stack's definition;
// bounded, single-flight, and it never wakes a frame (ADR-019).
void prefetch_on_resume(WindowDevice& group) noexcept;

// A snapshot with no pixel to render into (see viewport_has_area).
[[nodiscard]] inline bool has_zero_area(const hal::WindowMetrics& metrics) noexcept {
    return !viewport_has_area(metrics.physical_width, metrics.physical_height,
                              metrics.logical_width, metrics.logical_height);
}

// Maps a HAL window family onto the RHI presentation family a device must be created for (issue
// #155). A Linux build can present through both Xlib and Wayland; the HAL window knows which one
// this session uses, so the device never has to guess from the environment.
inline rhi::SurfacePlatform surface_platform_for(hal::WindowSystem window_system) {
    switch (window_system) {
    case hal::WindowSystem::Win32:
        return rhi::SurfacePlatform::Win32;
    case hal::WindowSystem::Xlib:
        return rhi::SurfacePlatform::Xlib;
    case hal::WindowSystem::Wayland:
        return rhi::SurfacePlatform::Wayland;
    case hal::WindowSystem::Android:
        return rhi::SurfacePlatform::Android;
    case hal::WindowSystem::NoWindow:
        break;
    }
    return rhi::SurfacePlatform::Auto;
}

// The measurer a host's layout engine should use: the caller's explicit one wins, otherwise the
// presentation's own real-face measurer. Layout and the glyph renderer then share one face (#314).
inline std::shared_ptr<const ui::text::TextMeasurer>
layout_measurer(const std::shared_ptr<const ui::text::TextMeasurer>& requested,
                const TextStack& text) {
    return requested != nullptr ? requested : text.measurer;
}

// The RHI device, or null when the machine has no usable device (tests/tools then skip).
// `validation` turns the Khronos validation layer (plus synchronization validation) on for this
// device; a GPU test reads the backend's validation_message_count() to assert a run was clean.
// `surface` is the presentation family the device will be asked to build surfaces for; `Auto` keeps
// the environment-based resolution for callers that have no window.
//
// `backend` selects the RHI implementation (issue #228). `Vulkan` is production. `Null` is the
// deterministic backend the multi-window acceptance runs on: it records commands instead of
// presenting, so it needs no surface and works on a headless lane, while the platform window, the
// input path and the metrics path are still real. The pipeline factories below are Vulkan-specific,
// so a null-backend group reports `available()` and then fails `ensure_presentation` with a
// diagnostic rather than pretending to present; the multi-window test therefore exercises the
// *device sharing* half on the null backend and the *presentation* half on a real one.
inline std::unique_ptr<rhi::Device>
create_device(bool validation = false, rhi::SurfacePlatform surface = rhi::SurfacePlatform::Auto,
              rhi::Backend backend = rhi::Backend::Vulkan) {
    rhi::DeviceDesc desc;
    desc.backend = backend;
    desc.validation = validation;
    desc.device_index = -1;
    desc.surface = surface;
    try {
        if (backend == rhi::Backend::Null) {
            return tessera::rendering::null::create_null_device(desc);
        }
#if defined(TESSERA_HAS_D3D11)
        if (backend == rhi::Backend::D3D11) {
            return tessera::rendering::d3d11::create_d3d11_device(desc);
        }
#endif
#if defined(TESSERA_HAS_D3D12)
        if (backend == rhi::Backend::D3D12) {
            return tessera::rendering::d3d12::create_d3d12_device(desc);
        }
#endif
        return tessera::rendering::vulkan::create_vulkan_device(desc);
    } catch (const std::exception&) {
        return nullptr;
    }
}

inline std::unique_ptr<rhi::Pipeline>
create_pipeline(rhi::Device& device, rhi::TextureFormat format, std::uint32_t sample_count = 1) {
    auto desc = tessera::rendering::vulkan::batched2d_pipeline_desc(format, sample_count);
    desc.color_format = format;
    // The second sampled set only keeps this layout compatible with the blend-composite pipeline's
    // (Vulkan needs fully compatible set layouts across a pass reopen). A device that cannot bind
    // it never creates that pipeline, and refuses a layout declaring it, so ask only when it can.
    desc.second_sampled = desc.second_sampled && device.supports_second_sampled_target();
    return device.create_pipeline(desc);
}

// The dual-source LCD text pipeline (display-aware-rendering.md section 3.4.1). Null when the
// device cannot blend per channel or refuses the pipeline; the window then resolves grayscale text.
inline std::unique_ptr<rhi::Pipeline>
create_lcd_pipeline(rhi::Device& device, rhi::TextureFormat format, std::uint32_t sample_count) {
    if (!device.supports_dual_source_blend()) {
        return nullptr;
    }
    auto desc = tessera::rendering::vulkan::batched2d_lcd_pipeline_desc(format, sample_count);
    desc.color_format = format;
    return device.create_pipeline(desc);
}

// The NV12 video pipeline (RHI 1.37); the caller checks `external_texture_caps().nv12_sampling`.
inline std::unique_ptr<rhi::Pipeline>
create_nv12_pipeline(rhi::Device& device, rhi::TextureFormat format, std::uint32_t sample_count) {
    auto desc = tessera::rendering::vulkan::batched2d_nv12_pipeline_desc(format, sample_count);
    desc.color_format = format;
    return device.create_pipeline(desc);
}

// The single-sample pipeline that presents a 4x frame (S8, display-aware-rendering section 4): the
// same batched2d shader and vertex layout, one sample, and no blending. No blending matters: the
// present quad replaces the frame target with the resolved image's own encoded pixels, so the
// result equals what a direct 1-sample frame would have written (a second alpha composite over the
// clear would darken a translucent frame). Created only when the presentation resolves to 4x.
inline std::unique_ptr<rhi::Pipeline> create_present_pipeline(rhi::Device& device,
                                                              rhi::TextureFormat format) {
    auto desc = tessera::rendering::vulkan::batched2d_pipeline_desc(format, 1);
    desc.blend = rhi::BlendMode::None;
    return device.create_pipeline(desc);
}

// The two glass pipelines a backdrop composite records (issue #244): the horizontal blur draws into
// a pooled offscreen target with no blending, the composite draws over the frame target with alpha
// blending so the rounded clip antialiases and the node opacity folds in. Both are created for the
// frame target's format, like the 2D pipeline.
struct GlassPipelines {
    std::unique_ptr<rhi::Pipeline> blur;
    std::unique_ptr<rhi::Pipeline> composite;
    // The layer mask step (RHI 1.19, issue #617): optional, so a device that cannot create it only
    // loses `mask-image`, never the window.
    std::unique_ptr<rhi::Pipeline> mask;
    // The combine steps of a `mask-composite` layer (RHI 1.21); optional like `mask`.
    std::unique_ptr<rhi::Pipeline> mask_out;
    std::unique_ptr<rhi::Pipeline> mask_xor;
    // The `mix-blend-mode` composite (RHI 1.27): optional like `mask`; a device without a second
    // sampled target refuses it and blended layers composite as `normal` (counted).
    std::unique_ptr<rhi::Pipeline> blend;
};

// The two pipelines the first frame needs (ADR-145 decision 4, issue #1860): the mandatory blur
// and composite. A device that cannot create either fails presentation, exactly as before.
inline GlassPipelines create_core_glass_pipelines(rhi::Device& device, rhi::TextureFormat format) {
    GlassPipelines pipelines;
    pipelines.blur = device.create_pipeline(
        tessera::rendering::vulkan::glass_blur_pipeline_desc(format, rhi::BlendMode::None));
    pipelines.composite = device.create_pipeline(
        tessera::rendering::vulkan::glass_blur_pipeline_desc(format, rhi::BlendMode::Alpha));
    return pipelines;
}

// One optional glass pipeline, for the pre-warm scheduler: a capability the device lacks is null,
// not a presentation failure. `blend_composite` selects the second-program mix-blend pipeline.
inline std::unique_ptr<rhi::Pipeline> create_optional_glass_pipeline(rhi::Device& device,
                                                                     rhi::TextureFormat format,
                                                                     rhi::BlendMode blend,
                                                                     bool blend_composite = false) {
    try {
        return device.create_pipeline(
            blend_composite ? tessera::rendering::vulkan::blend_composite_pipeline_desc(format)
                            : tessera::rendering::vulkan::glass_blur_pipeline_desc(format, blend));
    } catch (const std::exception&) {
        return nullptr;
    }
}

inline GlassPipelines create_glass_pipelines(rhi::Device& device, rhi::TextureFormat format) {
    GlassPipelines pipelines = create_core_glass_pipelines(device, format);
    pipelines.mask = create_optional_glass_pipeline(device, format, rhi::BlendMode::DestinationIn);
    pipelines.mask_out = create_optional_glass_pipeline(device, format, rhi::BlendMode::SourceOut);
    pipelines.mask_xor = create_optional_glass_pipeline(device, format, rhi::BlendMode::Xor);
    pipelines.blend = create_optional_glass_pipeline(device, format, rhi::BlendMode::None, true);
    return pipelines;
}

inline std::unique_ptr<rhi::Texture> create_white(rhi::Device& device) {
    const std::array<std::uint8_t, 4> white = {255, 255, 255, 255};
    rhi::TextureDesc desc;
    desc.extent = {1, 1};
    desc.pixels = white.data();
    desc.row_pitch = 4;
    return device.create_texture(desc);
}

// The frame clear color. A translucent window clears to transparent black so the OS material shows
// through where the stylesheet paints nothing (glass-v1.md section 6); every other window clears to
// the canvas colour, white as a browser's default canvas is (ADR-063), so a frame never presents
// uninitialized pixels. An author paints the window with a background on the root.
inline rhi::Color frame_clear_color(bool translucent_presentation,
                                    const std::optional<rhi::Color>& canvas = std::nullopt) {
    if (translucent_presentation) {
        return rhi::rgba8(0, 0, 0, 0);
    }
    // The app's own canvas colour, opaque, when it sets one: a window that is being grown shows the
    // clear wherever no frame has painted yet, and white there flashes against a dark page.
    return canvas.has_value() ? rhi::Color{canvas->r, canvas->g, canvas->b, 1.0f}
                              : rhi::rgba8(255, 255, 255);
}

// Clears to the app window background so a frame never presents uninitialized pixels. A translucent
// window clears to transparent black instead: the OS material shows through where the stylesheet
// paints nothing (glass-v1.md section 6).
inline rhi::RenderTargetDesc target_desc(rhi::Extent2D extent, rhi::TextureFormat format,
                                         rhi::Color clear_color = rhi::rgba8(255, 255, 255),
                                         std::uint32_t sample_count = 1) {
    rhi::RenderTargetDesc desc;
    desc.extent = extent;
    desc.format = format;
    desc.load_op = rhi::LoadOp::Clear;
    desc.store_op = rhi::StoreOp::Store;
    desc.clear_color = clear_color;
    desc.sample_count = sample_count;
    return desc;
}

} // namespace tessera::app::detail
