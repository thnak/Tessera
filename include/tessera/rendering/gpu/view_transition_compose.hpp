// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/glass_compositor.hpp"
#include "tessera/rendering/gpu/view_transition_images.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <cstdint>

namespace tessera::rendering::gpu {

// How one of the two images is drawn this frame, in device pixels (the pseudo-element style of
// docs/specs/view-transitions-v1.md section 5 after the UI side applied the DPI scale).
struct ViewTransitionLayer {
    float opacity = 1.0f;
    float translate_x = 0.0f;
    float translate_y = 0.0f;
    // `inset()` edges cut from the translated image.
    float inset_top = 0.0f;
    float inset_right = 0.0f;
    float inset_bottom = 0.0f;
    float inset_left = 0.0f;
    // `clip-path: circle()`: the SDF clip pass needs the circle's centre and radius in the same
    // device-pixel space as the translation; a layer with this set returns UnsupportedClip when
    // no SDF clip pipeline can run (view_transition_compose.hpp `circle_clip_supported()`).
    bool circle_clip = false;
    float circle_x = 0.0f;
    float circle_y = 0.0f;
    float circle_radius = 0.0f;
    int z_index = 0;
};

struct ViewTransitionComposePlan {
    ViewTransitionLayer old_layer;
    ViewTransitionLayer new_layer;
    // Draws the lower layer at opacity 1. Both images are opaque window images, so source-over of
    // the upper layer at opacity p over an opaque base equals the lerp a cross-fade means; without
    // it a (1 - p) base over the cleared frame would dip towards the clear colour at p = 0.5 (the
    // web gets this from `plus-lighter`, which the layer pipelines do not have).
    bool opaque_base = true;
};

// The block `view_transition.frag` reads (112 bytes, every vec4 16-byte aligned). It carries both
// image styles so one fullscreen pass can apply the circle/inset SDF clip and composite both
// images; the CPU side folds `opaque_base` into the lower layer's opacity.
struct ViewTransitionShaderPushConstants {
    float extent_flags[4] = {1.0f, 1.0f, 0.0f, 0.0f}; // width, height, reserved, reserved
    float old_style[4] = {1.0f, 0.0f, 0.0f, 0.0f};    // opacity, tx, ty, clip kind
    float old_circle[4] = {0.0f, 0.0f, 0.0f, 0.0f};   // cx, cy, r, z-index
    float old_inset[4] = {0.0f, 0.0f, 0.0f, 0.0f};    // top, right, bottom, left
    float new_style[4] = {1.0f, 0.0f, 0.0f, 0.0f};
    float new_circle[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float new_inset[4] = {0.0f, 0.0f, 0.0f, 0.0f};
};

static_assert(sizeof(ViewTransitionShaderPushConstants) == 112,
              "view_transition push constants must match the shader's 112-byte block");

enum class ViewTransitionComposeStatus : std::uint8_t {
    Composed,
    // A or B holds no content yet, or the images are not held.
    NotReady,
    // The frame target cannot be composited into (presentable, multisampled, size differs from the
    // images, no layer pipeline or pool).
    Unavailable,
    // A layer asked for a circle clip and no SDF clip pipeline can run it.
    UnsupportedClip,
};

// The capture and compose half of a view transition, recorded on the frame's own command list.
// Cross-fade, wipe and slide ride on GlassCompositor's isolated-layer composite; a circle/inset
// clip-path layer runs the single-sample `view_transition` SDF composite pipeline instead.
//
// One transition frame is, in order:
//   1. capture_old()      first composed frame only: copy the last presented frame into A, while
//                         the frame target still holds it (before any pass of this frame clears
//                         it);
//   2. begin_new_image()  the caller renders the new UI into B with its usual passes;
//   3. compose()          the frame pass over the window target is broken and compose() draws A and
//                         B through the effect, reopening the pass through the frame's seam.
// Nothing waits: no fence, no device idle, no readback. Retirement of A and B is the pool's
// rotation rule (ViewTransitionImages::release).
class ViewTransitionCompositor {
public:
    // Both are borrowed and must outlive this. `circle_clip_pipeline` is optional (borrowed): the
    // view_transition program a circle/inset clip-path layer needs (`second_sampled`, RHI 1.27);
    // without it circle-reveal has no SDF mask pass.
    ViewTransitionCompositor(GlassCompositor& glass, ViewTransitionImages& images,
                             rhi::Pipeline* circle_clip_pipeline = nullptr);

    // Call once per frame, with the frame index the pool was begun with (it is the retirement
    // point of the images).
    void begin_frame(std::uint64_t frame_index);

    // True when compose() can run into `frame_target`: layers are supported on it and its extent
    // matches the images.
    [[nodiscard]] bool can_compose(const rhi::RenderTarget& frame_target) const;

    // True when a layer with a circle/inset clip can compose: the SDF clip pipeline exists with a
    // single-sample layout and the device can bind a second sampled target (RHI 1.27).
    [[nodiscard]] bool circle_clip_supported() const;
    // Replaces the optional circle-clip pipeline (borrowed), for a caller that builds it later.
    void set_circle_clip_pipeline(rhi::Pipeline* pipeline) noexcept {
        circle_clip_pipeline_ = pipeline;
    }

    // True when compose() writes every pixel of an `extent` target opaquely, given opaque images:
    // the clip pass always does (it does not blend), otherwise the lower layer must be opaque,
    // unmoved and uncut. What the target held before does not show then.
    [[nodiscard]] static bool covers(const ViewTransitionComposePlan& plan, rhi::Extent2D extent);

    // Copies `presented` (the target holding the last presented frame) into A. False, recording
    // nothing, when images are not held, `presented` is presentable or multisampled, or its
    // extent or format differs from A; a picture the GPU cannot read cannot start a transition.
    [[nodiscard]] bool capture_old(rhi::CommandList& commands, const rhi::RenderTarget& presented);

    // B and the pass descriptor to render the new UI into it; null when images are not held.
    [[nodiscard]] rhi::RenderTarget* begin_new_image();
    [[nodiscard]] rhi::RenderTargetDesc new_image_desc() const;
    // The pass that rendered B is closed.
    void end_new_image();

    // Draws the images into the frame target (pass already broken by the caller) per `plan`, lower
    // z first. Between the two layers the compositor ends the frame pass its own composite
    // reopened (a target is only sampled outside a pass); on return the pass is open again through
    // `frame.seam`, also when both layers were invisible. On any other status nothing was recorded
    // and the pass is still broken.
    [[nodiscard]] ViewTransitionComposeStatus compose(const GlassCompositor::FrameContext& frame,
                                                      const ViewTransitionComposePlan& plan);

    [[nodiscard]] std::uint64_t captures() const {
        return captures_;
    }
    [[nodiscard]] std::uint64_t composes() const {
        return composes_;
    }
    // Layer composites recorded (zero-area layers record none).
    [[nodiscard]] std::uint64_t layer_draws() const {
        return layer_draws_;
    }

    // Packs the shader push constants for `plan` at `extent` (CPU twin for tests). The lower-z
    // layer's opacity is folded to 1 when `opaque_base` is set.
    [[nodiscard]] static ViewTransitionShaderPushConstants
    shader_constants(rhi::Extent2D extent, const ViewTransitionComposePlan& plan);

private:
    [[nodiscard]] bool draw_layer(const GlassCompositor::FrameContext& frame,
                                  rhi::RenderTarget& image, const ViewTransitionLayer& layer,
                                  float opacity, bool& pass_open);
    [[nodiscard]] ViewTransitionComposeStatus
    compose_with_clip(const GlassCompositor::FrameContext& frame,
                      const ViewTransitionComposePlan& plan);

    GlassCompositor* glass_ = nullptr;
    ViewTransitionImages* images_ = nullptr;
    rhi::Pipeline* circle_clip_pipeline_ = nullptr;
    std::uint64_t frame_index_ = 0;
    std::uint64_t captures_ = 0;
    std::uint64_t composes_ = 0;
    std::uint64_t layer_draws_ = 0;
};

} // namespace tessera::rendering::gpu
