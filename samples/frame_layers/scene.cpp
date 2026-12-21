// SPDX-License-Identifier: MIT

#include "scene.hpp"

#include <cstdint>
#include <string>

namespace frame_layers {

namespace app = tessera::app;

namespace {

// A full-target clear: the underlay owns the background on a full repaint.
void clear_target(const app::FrameLayerContext& context, rhi::Color color) {
    rhi::RenderTargetDesc desc;
    desc.extent = context.target.extent();
    desc.format = context.target.format();
    desc.sample_count = context.target.sample_count();
    desc.clear_color = color;
    context.commands.begin_render_pass(context.target, desc);
    context.commands.end_render_pass();
}

// Fills (or creates) a small solid source target for a later copy.
rhi::RenderTarget* solid_source(std::unique_ptr<rhi::RenderTarget>& target,
                                const app::FrameLayerContext& context, std::uint32_t extent,
                                rhi::Color color) {
    rhi::RenderTargetDesc desc;
    desc.extent = {extent, extent};
    desc.format = context.target.format();
    desc.clear_color = color;
    if (target == nullptr) {
        target = context.device.create_render_target(desc);
    }
    context.commands.begin_render_pass(*target, desc);
    context.commands.end_render_pass();
    return target.get();
}

} // namespace

void underlay_record(void* user, const app::FrameLayerContext& context) {
    auto* state = static_cast<LayerState*>(user);
    if (state == nullptr) {
        return;
    }
    ++state->underlay_calls;
    if (context.partial) {
        // A damage-only frame already holds the undamaged pixels; the underlay must not clear them.
        return;
    }
    clear_target(context, underlay_color(state->phase));
    // The moving band is a small solid source copied into the target. The graph declared this pass
    // as a colour-attachment write and the backend tracks the transfer command recorded here.
    rhi::RenderTarget* band = solid_source(state->band, context, kBand, band_color(state->phase));
    // The band travels from the left edge to the right edge of the presented region, always fully
    // on screen so the copy never addresses an out-of-bounds destination.
    const std::uint32_t travel =
        context.presented.width > kBand ? context.presented.width - kBand : 0U;
    const auto x = static_cast<std::int32_t>(state->phase * static_cast<float>(travel));
    const auto y =
        static_cast<std::int32_t>(context.presented.height) - static_cast<std::int32_t>(kBand) - 12;
    context.commands.copy_target_region(*band, rhi::Scissor{0, 0, kBand, kBand}, context.target,
                                        rhi::Offset2D{x, y});
    if (state->animate) {
        state->phase += state->speed;
        while (state->phase >= 1.0f) {
            state->phase -= 1.0f;
        }
    }
}

void overlay_record(void* user, const app::FrameLayerContext& context) {
    auto* state = static_cast<LayerState*>(user);
    if (state == nullptr) {
        return;
    }
    ++state->overlay_calls;
    rhi::RenderTarget* marker = solid_source(state->marker, context, kMarker, kMarkerColor);
    const std::uint32_t margin = 10;
    const std::uint32_t x =
        context.presented.width > kMarker + margin ? context.presented.width - kMarker - margin : 0;
    context.commands.copy_target_region(
        *marker, rhi::Scissor{0, 0, kMarker, kMarker}, context.target,
        rhi::Offset2D{static_cast<std::int32_t>(x), static_cast<std::int32_t>(margin)});
}

bool wants_frame(void* user) {
    const auto* state = static_cast<const LayerState*>(user);
    return state != nullptr && state->animate;
}

Scene::Scene() {
    // The first child is a transparent stack: the engine uses the root's first child as the page
    // colour, so an opaque first child would tint the whole window and hide the underlay.
    auto container = std::make_unique<tessera::ui::Node>(9001);
    container->set_element_kind("View");
    container->set_class_name("stack");
    tessera::ui::Node& stack = root.add_child(std::move(container));

    auto card_owner = std::make_unique<tessera::ui::Node>(9002);
    card_owner->set_element_kind("View");
    card_owner->set_class_name("card");
    tessera::ui::Node& card_node = stack.add_child(std::move(card_owner));
    add_label(card_node, 9003, "Opaque card");
    this->card = &card_node;

    auto panel_owner = std::make_unique<tessera::ui::Node>(9004);
    panel_owner->set_element_kind("View");
    panel_owner->set_class_name("panel");
    tessera::ui::Node& panel_node = stack.add_child(std::move(panel_owner));
    add_label(panel_node, 9005, "Translucent panel");
    this->panel = &panel_node;
}

void Scene::add_label(tessera::ui::Node& parent, tessera::ui::NodeId id, std::string_view text) {
    auto label = std::make_unique<tessera::ui::Node>(id);
    label->set_element_kind("Text");
    label->set_class_name("label");
    tessera::ui::PaintData paint;
    paint.kind = tessera::ui::PaintKind::Text;
    paint.text = std::string(text);
    label->set_paint_data(std::move(paint));
    (void)parent.add_child(std::move(label));
}

tessera::ui::style::CompiledStyleSheet stylesheet() {
    return tessera::ui::style::compile_stylesheet(R"(
.stack {
  display: flex;
  flex-direction: column;
  padding: 20px;
}
.card {
  width: 180px;
  height: 96px;
  border-radius: 12px;
  background-color: #f1f5f9;
  margin-bottom: 16px;
}
.panel {
  width: 240px;
  height: 96px;
  border-radius: 12px;
  background-color: rgba(255, 255, 255, 0.25);
}
.label {
  font-size: 14px;
  color: #0f172a;
  padding: 10px;
}
)");
}

} // namespace frame_layers
