// SPDX-License-Identifier: MIT
//
// The target a window frame paints into (window_present_targets.cpp). One decision covers every
// reason a frame does not paint straight into the acquired swapchain image: an adaptive
// render-scale downgrade (rendered smaller and resampled), a glass frame (the backdrop copy needs
// a readable target), the S8 4x presentation (resolved and sampled), the ADR-083 frame target
// (painted, then copied), and a composing view transition (composited into the frame target).

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/types.hpp"

namespace tessera::app::detail {

// `target` stays null for the direct path; the caller fills it with the acquired image. Nullopt
// from prepare_paint_target() means the frame cannot be painted this attempt (a 4x allocation
// failed): the caller reports a skipped frame before acquiring an image instead of starting a
// mismatched pass.
struct PaintTarget {
    rhi::RenderTarget* target = nullptr;
    rhi::RenderTargetDesc desc;
    bool offscreen = false;
    bool msaa = false;
    bool scaled = false;
    bool composite = false; // painted into frame_target, then copied into the image (ADR-083)
};

} // namespace tessera::app::detail
