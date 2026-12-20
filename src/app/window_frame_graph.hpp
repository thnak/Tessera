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
#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/scale/render_target_extent.hpp"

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

    // Builder/plan for one frame; reset keeps capacity and allocates nothing.
    void begin();
    [[nodiscard]] tessera::rendering::frame_graph::FrameGraph& builder() {
        return graph_;
    }
    [[nodiscard]] bool compile(const tessera::rendering::frame_graph::CompileDesc& desc);
    [[nodiscard]] const tessera::rendering::frame_graph::CompiledFrameGraph& plan() const {
        return plan_;
    }
    // Binds `state.paint_target` (resource 0) and, when present, `state.image_target` (resource 1)
    // and records the compiled plan. Returns false when the plan or a binding is invalid; the
    // executor refuses before recording any command.
    [[nodiscard]] bool record(rhi::CommandList& commands, const FrameGraphFrameState& state);

private:
    tessera::rendering::frame_graph::FrameGraph graph_;
    tessera::rendering::frame_graph::CompiledFrameGraph plan_;
    std::array<tessera::rendering::frame_graph::FrameGraphResourceBinding, kFrameGraphMaxResources>
        bindings_{};
    std::vector<rhi::ResourceStateTransition> scratch_;
};

} // namespace tessera::app::detail
