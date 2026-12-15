// SPDX-License-Identifier: MIT
//
// The CPU-slice attach context (spec section 5.1, with the device half deferred). The spec's
// `CustomElementContext` exposes `rhi::Device&`, an `ElementResourceCache&` and a `FrameArena&`;
// slice 1 has no GPU, so none of those exist yet. What is stable from slice 1 on is the *shape*:
// an interface object the host hands to `on_attach`, carrying the manifest and the current frame
// facts. The render slice adds a separate `CustomElementRenderContext` (declared here, empty) for
// command recording and slots the device in there, so growing this context never changes the
// `CustomElement` vtable the generated registry (slice 6) compiles subclasses against. The
// resource cache arrives with the render slice and plugs in behind this same interface.

#pragma once

#include "tessera/element/frame_info.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <cstdint>
#include <expected>
#include <functional>

namespace tessera::element {

// Borrowed during `on_attach` only; the element copies what it keeps.
class CustomElementContext {
public:
    CustomElementContext(const ElementManifest& manifest, FrameInfo frame)
        : manifest_(manifest),
          frame_(frame) {}

    CustomElementContext(const CustomElementContext&) = delete;
    CustomElementContext& operator=(const CustomElementContext&) = delete;

    [[nodiscard]] const ElementManifest& manifest() const {
        return manifest_;
    }
    [[nodiscard]] FrameInfo frame() const {
        return frame_;
    }
    void set_frame(FrameInfo frame) {
        frame_ = frame;
    }

private:
    const ElementManifest& manifest_;
    FrameInfo frame_;
};

// The offscreen render context of spec section 5.1 (slice 5 as built): the host builds one per
// `on_render` call inside `ElementSceneHost::render_tick` (pre-paint, UI thread in this engine)
// and hands the element the open pass's `commands` to record into, plus the logical viewport,
// the pixel size, the frame facts, and an idempotent `request_render` (the only bridge/host call
// allowed from inside `on_render`; every other mutation is refused with
// `TESSERA_ELEMENT_RENDER_REENTRANT`, see `ElementHost::render`).
//
// Deviation from the spec spelling, named: §5.1 shows `TextureView* color()`/`depth()`.
// This RHI has no `TextureView` class (targets are the addressable objects; `bind_sampled_target`
// samples a target). The context therefore exposes the pass's `RenderTarget`s:
// `color_target()` (never null) and `depth_target()` (null when the entry has no depth
// attachment). Recording happens between the host's own `begin_render_pass`/`end_render_pass`,
// so the element never opens, closes, submits or copies the pass.
class CustomElementRenderContext {
public:
    CustomElementRenderContext() = default;

    void set_commands(rendering::rhi::CommandList* commands) noexcept {
        commands_ = commands;
    }
    [[nodiscard]] rendering::rhi::CommandList* commands() noexcept {
        return commands_;
    }
    [[nodiscard]] const rendering::rhi::CommandList* commands() const noexcept {
        return commands_;
    }
    void set_color_target(rendering::rhi::RenderTarget* target) noexcept {
        color_target_ = target;
    }
    [[nodiscard]] rendering::rhi::RenderTarget* color_target() noexcept {
        return color_target_;
    }
    void set_depth_target(rendering::rhi::RenderTarget* target) noexcept {
        depth_target_ = target;
    }
    // Null when the entry owns no depth attachment (spec §7.1: only elements whose pipeline
    // declares depth get one).
    [[nodiscard]] rendering::rhi::RenderTarget* depth_target() noexcept {
        return depth_target_;
    }
    void set_viewport(rendering::rhi::Rect viewport) noexcept {
        viewport_ = viewport;
    }
    [[nodiscard]] rendering::rhi::Rect viewport() const noexcept {
        return viewport_;
    }
    void set_pixel_size(rendering::rhi::Extent2D size) noexcept {
        pixel_size_ = size;
    }
    [[nodiscard]] rendering::rhi::Extent2D pixel_size() const noexcept {
        return pixel_size_;
    }
    [[nodiscard]] FrameInfo frame() const {
        return frame_;
    }
    void set_frame(FrameInfo frame) {
        frame_ = frame;
    }
    // Idempotent re-render request (spec §5.1, `onDemand` mode): sets the entry's render-needed
    // flag; the next `render_tick` re-renders. Safe to call from inside `on_render`.
    void set_request_render(std::function<void()> request) {
        request_render_ = std::move(request);
    }
    void request_render() {
        if (request_render_) {
            request_render_();
        }
    }

private:
    rendering::rhi::CommandList* commands_ = nullptr;
    rendering::rhi::RenderTarget* color_target_ = nullptr;
    rendering::rhi::RenderTarget* depth_target_ = nullptr;
    rendering::rhi::Rect viewport_{};
    rendering::rhi::Extent2D pixel_size_{};
    FrameInfo frame_;
    std::function<void()> request_render_;
};

} // namespace tessera::element
