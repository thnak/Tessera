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

// The render-thread context of spec section 5.1, declared now so the base ABI is final before the
// generated registry compiles against it. Slice 1 has no renderer to fill it; `on_render` is not
// on the slice-1 vtable.
class CustomElementRenderContext {
public:
    CustomElementRenderContext() = default;

    [[nodiscard]] FrameInfo frame() const {
        return frame_;
    }
    void set_frame(FrameInfo frame) {
        frame_ = frame;
    }

private:
    FrameInfo frame_;
};

} // namespace tessera::element
