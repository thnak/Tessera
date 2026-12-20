// SPDX-License-Identifier: MIT
//
// The window frame as a frame-graph configuration (ADR-146 landing 3, issue #1854). Replaces the
// hand-written paint-target decision tree: each frame declares its paint/compose passes and target
// resources in a FrameGraph and records them through record_frame_graph(). The renderer and view
// transition callbacks own their RHI render passes (self_managed), while the graph derives the
// paint->compose transition and the pass order. The frame target, scaled/MSAA targets and acquired
// image stay window-owned and are bound per frame.

#pragma once

#include "frame_layer_pass.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph_diagnostics.hpp"
#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"
#include "tessera/rendering/frame_graph/frame_graph_plan_cache.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/scale/render_target_extent.hpp"
#include "window_impl_constants.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace tessera::app::detail {

namespace rhi = tessera::rendering::rhi;
using FrameGraphPassContext = tessera::rendering::frame_graph::FrameGraphPassContext;

inline constexpr std::size_t kFrameGraphMaxResources = 4;
// paint + compose + underlay + overlay, with headroom for the next feature landing.
inline constexpr std::size_t kFrameGraphMaxPasses = 6;
inline constexpr std::size_t kFrameGraphMaxTransitions = 16;

// Per-frame state shared by the planner in window_frame.cpp, the graph callbacks and the paint/
// compose bodies (window_frame_passes.cpp). The renderer owns the paint pass and the compose/
// present pass owns its RHI pass/commands; `paint_target` is the chosen target and `image_target`
// the acquired swapchain image (direct binding uses it as the paint target).
struct FrameGraphFrameState {
    void* owner = nullptr;
    rhi::CommandList* commands = nullptr;
    rhi::RenderTarget* paint_target = nullptr;
    rhi::RenderTarget* image_target = nullptr;
    rhi::RenderTargetDesc desc;
    rhi::Extent2D presented{};
    rhi::Extent2D scene_extent{};
    rhi::Color clear_color{};
    rhi::TextureFormat format = rhi::TextureFormat::R8G8B8A8Unorm;
    ui::scale::AdaptiveTargetExtent adaptive{};
    bool full_repaint = false;
    bool partial = false;
    bool offscreen = false;
    bool msaa = false;
    bool scaled = false;
    bool composite = false;
    bool view_transition_compose = false;
    std::size_t slot = 0;
    std::uint32_t image_index = 0;
    bool composite_damage_only = false;
    bool composite_probed = false;
    double record_mark_s = 0.0;
    double record_accum_ms = 0.0;
    diagnostics::TraceSpan* record_pre = nullptr;
    std::optional<diagnostics::TraceSpan>* record_post = nullptr;
    // The underlay/overlay passes (ADR-146 landing 4, issue #1850); their hooks are null unless one
    // is registered, and their target/partial/damage are bound before record().
    FrameLayerPassState underlay_pass;
    FrameLayerPassState overlay_pass;
};

class WindowFrameGraph {
public:
    WindowFrameGraph();

    WindowFrameGraph(const WindowFrameGraph&) = delete;
    WindowFrameGraph& operator=(const WindowFrameGraph&) = delete;

    // Registers the stable graph counters in the borrowable registry (null is fine). Called once,
    // when the window driver is constructed.
    void init_diagnostics(tessera::diagnostics::MetricsRegistry* metrics) noexcept {
        diagnostics_.bind(metrics);
    }

    // Builder/plan for one frame; reset keeps capacity and allocates nothing.
    void begin();
    [[nodiscard]] tessera::rendering::frame_graph::FrameGraph& builder() {
        return graph_;
    }
    [[nodiscard]] bool compile(const tessera::rendering::frame_graph::CompileDesc& desc);
    [[nodiscard]] const tessera::rendering::frame_graph::CompiledFrameGraph& plan() const {
        return cache_.plan();
    }
    // Binds `state.paint_target` (resource 0) and, when present, `state.image_target` (resource 1)
    // and records the compiled plan. Returns false when the plan or a binding is invalid; the
    // executor refuses before recording any command.
    [[nodiscard]] bool record(rhi::CommandList& commands, FrameGraphFrameState& state,
                              tessera::diagnostics::TraceRecorder* trace, std::uint64_t frame);
    // Arms the per-pass timestamp ring before the first command of `commands`; a device without
    // the capability returns false and the frame counts its passes as unavailable samples.
    void arm_pass_timestamps(rhi::CommandList& commands, std::size_t slot);
    // Reads the completed slot's per-pass GPU intervals without waiting (call only after
    // is_complete()), publishes the trace Complete events and records the sample counters.
    void read_completed_pass_timings(std::size_t slot, rhi::CommandList& commands,
                                     tessera::diagnostics::TraceRecorder* trace);

    [[nodiscard]] const tessera::rendering::frame_graph::FrameGraphDiagnostics&
    diagnostics() const noexcept {
        return diagnostics_;
    }
    // For a frame that did not compile a plan (a layer-only frame, ADR-146 landing 5 follow-up):
    // records that shape in the same configuration sample a compiled plan reports.
    [[nodiscard]] tessera::rendering::frame_graph::FrameGraphDiagnostics&
    diagnostics_mutable() noexcept {
        return diagnostics_;
    }
    // The pass timings of the last completed submission (CPU always; GPU where readable). Bounded
    // fixed storage, no allocation.
    struct CompletedPassTimings {
        std::array<tessera::rendering::frame_graph::FrameGraphPassTiming, kFrameGraphMaxPasses>
            timings{};
        std::uint32_t count = 0;
        std::uint32_t gpu_samples = 0;
        std::uint32_t gpu_unavailable = 0;
    };
    [[nodiscard]] const CompletedPassTimings& completed_pass_timings() const noexcept {
        return completed_;
    }

private:
    tessera::rendering::frame_graph::FrameGraph graph_;
    tessera::rendering::frame_graph::FrameGraphPlanCache cache_;
    tessera::rendering::frame_graph::FrameGraphDiagnostics diagnostics_;
    std::array<tessera::rendering::frame_graph::FrameGraphResourceBinding, kFrameGraphMaxResources>
        bindings_{};
    std::vector<rhi::ResourceStateTransition> scratch_;
    // Per frame slot: the pass timings of the submission in that slot and its record-time frame
    // number (the GPU trace events land when the slot's completion is observed).
    std::array<
        std::array<tessera::rendering::frame_graph::FrameGraphPassTiming, kFrameGraphMaxPasses>,
        kFramesInFlight>
        pass_timings_{};
    std::array<std::uint32_t, kFramesInFlight> pass_timing_count_{};
    std::array<bool, kFramesInFlight> pass_timestamps_armed_{};
    std::array<std::uint64_t, kFramesInFlight> pass_frame_{};
    CompletedPassTimings completed_{};
};

} // namespace tessera::app::detail
