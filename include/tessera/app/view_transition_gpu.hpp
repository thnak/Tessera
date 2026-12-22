// SPDX-License-Identifier: MIT

#pragma once

// GPU capture and compositing half of shared-element view transitions (ADR-139 decisions 3-6,
// docs/specs/element-transitions-v1.md sections 4-8, issue #1811). It bridges `AppHost`'s
// `ViewTransitionController` and the rendering layer: the old and new root images are painted with
// the named group subtrees omitted, each admitted group is painted onto its own old/new snapshot at
// its rect extent, and composition draws the root pair through the window-wide view-transition
// compositor and then every group through the shared-element group pipeline.

#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/gpu/glass_compositor.hpp"
#include "tessera/rendering/gpu/offscreen_target_pool.hpp"
#include "tessera/rendering/gpu/shared_element_compose.hpp"
#include "tessera/rendering/gpu/view_transition_compose.hpp"
#include "tessera/rendering/gpu/view_transition_images.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/animation/view_transition.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::paint {
class Batched2DSink;
class PaintTextMetricsSource;
} // namespace tessera::ui::paint

namespace tessera::ui::style {
class CompiledStyleSheet;
} // namespace tessera::ui::style

namespace tessera::ui::animation {
enum class ViewTransitionPseudoKind : std::uint8_t;
struct ViewTransitionVars;
struct ViewTransitionGroupVars;
} // namespace tessera::ui::animation

namespace tessera::app {

namespace rhi = tessera::rendering::rhi;

class AppHost;

struct ViewTransitionGpuConfig {
    // viewTransitionMaxMb for the root pair and every group snapshot together.
    std::uint64_t max_bytes = 64ull * 1024ull * 1024ull;
    rhi::TextureFormat format = rhi::TextureFormat::R8G8B8A8Unorm;
    // Frames the pool waits before destroying retired root/group targets (frames in flight).
    std::uint32_t frames_in_flight = 2;
    // viewTransitionMaxSharedElements used to bound old-side capture before pairing runs.
    std::uint32_t max_shared_elements = 8;
    rhi::Color clear_color{1.0f, 1.0f, 1.0f, 1.0f};
    // The optional SDF clip program a circle-reveal needs (RHI second_sampled); without it the
    // effect degrades to a cross-fade with the same progress.
    rhi::Pipeline* circle_clip_pipeline = nullptr;
};

class ViewTransitionGpu final : public ui::animation::ViewTransitionTextures {
public:
    ViewTransitionGpu(rhi::Device& device, rendering::gpu::Batched2DRenderer& renderer,
                      ui::paint::Batched2DSink& sink, rhi::Pipeline* group_pipeline,
                      ViewTransitionGpuConfig config = {});
    ~ViewTransitionGpu() override;

    ViewTransitionGpu(const ViewTransitionGpu&) = delete;
    ViewTransitionGpu& operator=(const ViewTransitionGpu&) = delete;

    // Installs this renderer as the host's texture provider and capture-hook receiver. `root` is
    // the scene root the host paints; it must outlive the attachment.
    void attach(AppHost& host, ui::Node& root);
    void detach();

    // Advances the pool's frame rotation; call once before each host begin_frame().
    void begin_frame(std::uint64_t frame_index);
    [[nodiscard]] std::uint64_t frame_index() const noexcept {
        return frame_index_;
    }
    // `lcd_text` is the window's LCD text permission (PaintContext::lcd_text), applied to the
    // opaque root images only: without it the captured UI drew grayscale text while the live frames
    // drew subpixel text, so text changed weight when a transition started and again when it ended.
    // Group snapshots are cleared transparent, which LCD text cannot blend over, so they keep
    // grayscale text.
    void set_paint_context(const ui::paint::PaintTextMetricsSource* text_metrics,
                           float device_scale, bool lcd_text = false) noexcept {
        text_metrics_ = text_metrics;
        device_scale_ = device_scale;
        lcd_text_ = lcd_text;
    }
    void set_clear_color(const rhi::Color& color) noexcept {
        config_.clear_color = color;
    }
    // Called after every captured scene or group is painted and before its pass ends, so a driver
    // can flush GPU work the paint queued on its own sink (vector icons); null is a no-op.
    void set_after_paint(void* context, void (*after_paint)(void*)) noexcept {
        after_paint_context_ = context;
        after_paint_ = after_paint;
    }
    // Destroys retired snapshot targets once the caller knows the GPU finished with them.
    void trim(bool all_complete);

    // ViewTransitionTextures: root pair A/B through the budgeted pool.
    bool acquire(std::uint32_t width_px, std::uint32_t height_px) override;
    // The frame target's size (the swapchain extent, which an oversized swapchain makes larger
    // than the window). The controller derives its request from logical size x scale, which rounds
    // differently (2078x1295 vs 2078x1294 at 1.5x), and the compositor refuses images that are not
    // exactly the frame target's size.
    void set_target_extent(std::uint32_t width_px, std::uint32_t height_px) noexcept {
        target_extent_ = rhi::Extent2D{width_px, height_px};
    }
    void release() override;

    // The driver reports that every submitted capture list finished: the renderer slots their
    // passes took are free again, so the renderer's rings go back to their normal length.
    void note_captures_idle();
    // The optional pipelines, once a background build finished them (both borrowed). Call it while
    // no transition runs, so an effect never changes halfway.
    void set_pipelines(rhi::Pipeline* circle_clip, rhi::Pipeline* group) noexcept {
        compositor_.set_circle_clip_pipeline(circle_clip);
        groups_.set_group_pipeline(group);
    }
    // True when a capture hooked during this begin_frame() recorded into a command list that the
    // frame must submit (take it and append the normal paint/composite before submitting).
    [[nodiscard]] bool has_pending_commands() const noexcept {
        return pending_ != nullptr;
    }
    [[nodiscard]] std::unique_ptr<rhi::CommandList> take_pending_commands() {
        return std::move(pending_);
    }

    // True when this frame's root composite writes every pixel of the destination opaquely, so
    // painting the UI under it would be wasted. False for a slide (the base image leaves part of
    // the window uncovered), a style override that moves or cuts it, and a translucent window.
    [[nodiscard]] bool covers_destination();
    // Records the root composite and every sampled group into `destination`. With `painted` the
    // target is loaded; without it (only after covers_destination()) the first pass opens it as
    // `destination_desc` says. The destination pass must be closed on entry (after the frame
    // renderer's end()) and stays closed on return. False: the caller paints the new UI.
    [[nodiscard]] bool compose(rhi::CommandList& commands, const rhi::RenderTarget& destination,
                               const rhi::RenderTargetDesc& destination_desc, bool painted = true);

    [[nodiscard]] bool supported() const noexcept;
    [[nodiscard]] std::uint64_t charged_bytes() const;
    [[nodiscard]] rendering::gpu::SharedElementCompositorStats group_stats() const;
    [[nodiscard]] rendering::gpu::OffscreenPoolStats pool_stats() const;
    [[nodiscard]] std::size_t group_count() const {
        return groups_.group_count();
    }

private:
    struct PseudoPaint {
        float opacity = 1.0f;
        float translate_x = 0.0f; // logical CSS pixels
        float translate_y = 0.0f;
        float scale_x = 1.0f;
        float scale_y = 1.0f;
        bool has_clip = false;
        ui::animation::ViewTransitionClipKind clip_kind =
            ui::animation::ViewTransitionClipKind::None;
        float circle_x = 0.0f; // logical CSS pixels
        float circle_y = 0.0f;
        float circle_r = 0.0f;
        float inset_top = 0.0f;
        float inset_right = 0.0f;
        float inset_bottom = 0.0f;
        float inset_left = 0.0f;
        bool has_z = false;
        int z_index = 0;
        std::optional<float> width; // logical CSS pixels (group override)
        std::optional<float> height;
    };
    struct GroupOverride {
        std::string name;
        PseudoPaint group;
        PseudoPaint old_image;
        PseudoPaint new_image;
        PseudoPaint image_pair;
    };

    static void capture_old_thunk(void* context);
    static void capture_new_thunk(void* context);
    void capture_old();
    void capture_new();
    void resolve_overrides();
    [[nodiscard]] static PseudoPaint
    pseudo_paint(const ui::style::CompiledStyleSheet& sheet,
                 ui::animation::ViewTransitionPseudoKind kind, std::string_view name,
                 const ui::animation::ViewTransitionVars& vars, float logical_width,
                 float logical_height, float window_logical_width, float window_logical_height,
                 const ui::animation::ViewTransitionGroupVars* group_vars = nullptr);
    [[nodiscard]] const GroupOverride* find_override(std::string_view name) const;
    void reserve_pass_slot();
    [[nodiscard]] bool render_root(rhi::CommandList& commands, bool into_new);
    [[nodiscard]] bool render_group(rhi::CommandList& commands, std::string_view name,
                                    const ui::Node& node, float rect_x, float rect_y, float rect_w,
                                    float rect_h, bool into_new);
    void ensure_pool_frame();
    // The root pair's plan with the pseudo-element overrides applied; null when nothing composes.
    [[nodiscard]] std::optional<rendering::gpu::ViewTransitionComposePlan> root_plan();

    rhi::Device* device_ = nullptr;
    rendering::gpu::Batched2DRenderer* renderer_ = nullptr;
    // Renderer passes recorded since every submitted capture last completed; each needs its own
    // vertex/clip slot, and an interrupting transition records while the earlier lists still run.
    std::uint32_t pending_passes_ = 0;
    rhi::Extent2D target_extent_{};
    ui::paint::Batched2DSink* sink_ = nullptr;
    // Declaration order matches construction: the budgeted pool outlives the images and group
    // snapshots charged to it, and the layer compositor lives over the pipeline set the renderer
    // already owns.
    rendering::gpu::OffscreenTargetPool pool_;
    rendering::gpu::ViewTransitionImages images_;
    rendering::gpu::GlassCompositor glass_;
    rendering::gpu::ViewTransitionCompositor compositor_;
    rendering::gpu::SharedElementCompositor groups_;
    ViewTransitionGpuConfig config_;
    std::uint64_t frame_index_ = 0;
    bool pool_started_ = false;
    bool broken_ = false;
    AppHost* host_ = nullptr;
    ui::Node* root_ = nullptr;
    const ui::paint::PaintTextMetricsSource* text_metrics_ = nullptr;
    float device_scale_ = 1.0f;
    bool lcd_text_ = false;
    void* after_paint_context_ = nullptr;
    void (*after_paint_)(void*) = nullptr;
    std::unique_ptr<rhi::CommandList> pending_;
    std::vector<ui::NodeId> omit_ids_;
    PseudoPaint overlay_;
    PseudoPaint root_group_;
    PseudoPaint root_pair_;
    PseudoPaint root_old_;
    PseudoPaint root_new_;
    std::vector<GroupOverride> overrides_;
    // Built by covers_destination() and used by the compose() that follows it.
    std::optional<rendering::gpu::ViewTransitionComposePlan> next_plan_;
};

} // namespace tessera::app
