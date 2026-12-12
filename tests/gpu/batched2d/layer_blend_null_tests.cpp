// SPDX-License-Identifier: MIT
//
// `mix-blend-mode` layers (Compositing 1 section 5, offscreen-layers.md section 5.2g) on the null
// backend, driven straight through Batched2DRenderer so the recorded command stream is what is
// asserted:
//  - a blended layer records the backdrop copy, both sampled binds (layer at slot 0, backdrop at
//    slot 1, RHI 1.27) and one unblended composite draw, counted in layer_blends_applied();
//  - without the blend pipeline (or the second-sampled capability) the layer composites as
//    `normal` (slot 0 only, counted in layer_blends_unsupported()), never dropped;
//  - a `normal` layer records exactly the stream it did before blends existed.

#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/gpu/glass_blur.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
using tessera::rendering::gpu::Batched2DConfig;
using tessera::rendering::gpu::Batched2DRenderer;
using tessera::rendering::gpu::GlassPipelines;
using tessera::rendering::gpu::LayerBlendMode;
using tessera::rendering::gpu::LayerFilterChain;
using tessera::rendering::null::NullCommandKind;
using tessera::rendering::null::NullCommandStats;

constexpr std::uint32_t kSize = 100;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "layer_blend_null: " << message << "\n";
    }
    return condition;
}

struct Fixture {
    std::unique_ptr<rhi::Device> device = tessera::rendering::null::create_null_device({});
    std::unique_ptr<rhi::RenderTarget> target =
        device->create_render_target(rhi::RenderTargetDesc{{kSize, kSize}});
    std::unique_ptr<rhi::Texture> white = device->create_texture(rhi::TextureDesc{{1, 1}});
    std::unique_ptr<rhi::Pipeline> pipeline = device->create_pipeline(rhi::PipelineDesc{});
    std::unique_ptr<rhi::Pipeline> blur = device->create_pipeline(rhi::PipelineDesc{});
    std::unique_ptr<rhi::Pipeline> composite = device->create_pipeline(rhi::PipelineDesc{});
    std::unique_ptr<rhi::Pipeline> blend = device->create_pipeline(rhi::PipelineDesc{});
    std::unique_ptr<rhi::CommandList> commands = device->create_command_list();

    const NullCommandStats& stats() const {
        return static_cast<const tessera::rendering::null::NullCommandList*>(commands.get())
            ->stats();
    }
};

rhi::RenderTargetDesc target_desc() {
    rhi::RenderTargetDesc desc;
    desc.extent = {kSize, kSize};
    desc.clear_color = rhi::rgba8(0, 0, 0);
    return desc;
}

const rhi::Rect kBox{10.0f, 10.0f, 40.0f, 40.0f};
const rhi::Color kRed{1.0f, 0.0f, 0.0f, 1.0f};

GlassPipelines with_blend(const Fixture& fixture) {
    return GlassPipelines{fixture.blur.get(), fixture.composite.get(), nullptr, nullptr, nullptr,
                          fixture.blend.get()};
}

GlassPipelines without_blend(const Fixture& fixture) {
    return GlassPipelines{fixture.blur.get(), fixture.composite.get()};
}

bool blended_layer_order() {
    Fixture fixture;
    Batched2DRenderer renderer(*fixture.device, *fixture.pipeline, *fixture.white, {},
                               with_blend(fixture));
    renderer.begin(*fixture.commands, *fixture.target, target_desc());
    renderer.push_rect({0.0f, 0.0f, 20.0f, 20.0f}, kRed); // the backdrop
    renderer.push_layer(kBox, 1.0f, LayerFilterChain{}, LayerBlendMode::Multiply);
    renderer.push_rect({20.0f, 20.0f, 20.0f, 20.0f}, kRed); // inside the layer
    renderer.pop_layer();
    renderer.push_rect({60.0f, 60.0f, 10.0f, 10.0f}, kRed); // after
    renderer.end();
    fixture.commands->submit();

    const NullCommandStats& stats = fixture.stats();
    bool ok =
        expect(renderer.layers_isolated() == 1 && renderer.layers_flat() == 0,
               "the blended layer was isolated") &&
        expect(renderer.layer_blends_applied() == 1 && renderer.layer_blends_unsupported() == 0,
               "the blend composite ran once") &&
        expect(stats.sampled_target_binds == 2, "layer and backdrop sampled binds") &&
        expect(stats.sampled_targets.size() == 2 && stats.sampled_targets[0].slot == 0 &&
                   stats.sampled_targets[1].slot == 1,
               "layer at slot 0, backdrop copy at slot 1") &&
        expect(stats.region_copies == 1, "one backdrop copy into the pooled target");
    if (!ok) {
        return false;
    }
    // Backdrop draw, layer draw, the one blend composite draw, the post-layer draw.
    ok = expect(stats.draws == 4, "backdrop, layer, blend composite, post-layer draws") && ok;
    // The pass skeleton: frame pass broken around the copy, layer pass, reopened frame pass.
    std::vector<NullCommandKind> skeleton;
    for (const NullCommandKind kind : stats.command_order) {
        if (kind == NullCommandKind::BeginRenderPass || kind == NullCommandKind::EndRenderPass ||
            kind == NullCommandKind::Draw || kind == NullCommandKind::BindSampledTarget ||
            kind == NullCommandKind::CopyTargetRegion || kind == NullCommandKind::Submit) {
            skeleton.push_back(kind);
        }
    }
    const std::vector<NullCommandKind> want{NullCommandKind::BeginRenderPass,
                                            NullCommandKind::Draw,
                                            NullCommandKind::EndRenderPass,
                                            NullCommandKind::BeginRenderPass,
                                            NullCommandKind::Draw,
                                            NullCommandKind::EndRenderPass,
                                            NullCommandKind::CopyTargetRegion,
                                            NullCommandKind::BindSampledTarget,
                                            NullCommandKind::BindSampledTarget,
                                            NullCommandKind::BeginRenderPass,
                                            NullCommandKind::Draw,
                                            NullCommandKind::Draw,
                                            NullCommandKind::EndRenderPass,
                                            NullCommandKind::Submit};
    return expect(skeleton == want, "pass/copy/bind skeleton of one blended layer") && ok;
}

bool blend_without_pipeline_is_normal() {
    Fixture fixture;
    Batched2DRenderer renderer(*fixture.device, *fixture.pipeline, *fixture.white, {},
                               without_blend(fixture));
    renderer.begin(*fixture.commands, *fixture.target, target_desc());
    renderer.push_rect({0.0f, 0.0f, 20.0f, 20.0f}, kRed);
    renderer.push_layer(kBox, 1.0f, LayerFilterChain{}, LayerBlendMode::Multiply);
    renderer.push_rect({20.0f, 20.0f, 20.0f, 20.0f}, kRed);
    renderer.pop_layer();
    renderer.end();
    fixture.commands->submit();

    const NullCommandStats& stats = fixture.stats();
    return expect(renderer.layers_isolated() == 1, "the layer still isolates") &&
           expect(renderer.layer_blends_applied() == 0 && renderer.layer_blends_unsupported() == 1,
                  "the blend fell back to normal, counted") &&
           expect(stats.sampled_target_binds == 1 && stats.region_copies == 0,
                  "one slot-0 composite and no backdrop copy") &&
           expect(stats.begin_render_passes == 3 && stats.end_render_passes == 3,
                  "the recording stays well formed");
}

bool flat_blend_is_counted() {
    Fixture fixture;
    Batched2DRenderer renderer(*fixture.device, *fixture.pipeline, *fixture.white, {}, {});
    renderer.begin(*fixture.commands, *fixture.target, target_desc());
    renderer.push_layer(kBox, 1.0f, LayerFilterChain{}, LayerBlendMode::Screen);
    renderer.push_rect({20.0f, 20.0f, 20.0f, 20.0f}, kRed);
    renderer.pop_layer();
    renderer.end();
    fixture.commands->submit();
    return expect(renderer.layers_flat() == 1 && renderer.layer_blends_unsupported() == 1 &&
                      renderer.layer_blends_applied() == 0,
                  "a flat blended layer counts its lost blend") &&
           expect(fixture.stats().sampled_target_binds == 0, "no composite recorded");
}

bool normal_layer_is_unchanged() {
    Fixture fixture;
    Batched2DRenderer renderer(*fixture.device, *fixture.pipeline, *fixture.white, {},
                               with_blend(fixture));
    renderer.begin(*fixture.commands, *fixture.target, target_desc());
    renderer.push_layer(kBox, 0.5f);
    renderer.push_rect({20.0f, 20.0f, 20.0f, 20.0f}, kRed);
    renderer.pop_layer();
    renderer.end();
    fixture.commands->submit();
    const NullCommandStats& stats = fixture.stats();
    return expect(renderer.layers_isolated() == 1 && renderer.layer_blends_applied() == 0 &&
                      renderer.layer_blends_unsupported() == 0,
                  "a normal layer records no blend") &&
           expect(stats.sampled_target_binds == 1 && stats.sampled_targets[0].slot == 0 &&
                      stats.region_copies == 0,
                  "the pre-blend single-bind composite stream");
}

} // namespace

int main() {
    const bool ok = blended_layer_order() && blend_without_pipeline_is_normal() &&
                    flat_blend_is_counted() && normal_layer_is_unchanged();
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "layer_blend_null: ok\n";
    return 0;
}
