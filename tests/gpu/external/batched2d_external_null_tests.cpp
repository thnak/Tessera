// SPDX-License-Identifier: MIT
//
// The external-texture quad of Batched2DRenderer on the null backend (RHI 1.37, issue #1302): when
// it is refused, what one records, that the batches around it rebind their own state, and that a
// frame graph can declare the import as a pass read.

#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

using namespace tessera::rendering;
namespace fg = tessera::rendering::frame_graph;
using Kind = null::NullCommandKind;

int failures = 0;

void expect(bool condition, const char* what) {
    if (!condition) {
        tessera::testing::err() << "batched2d_external: FAIL " << what << "\n";
        ++failures;
    }
}

constexpr rhi::Rect kWhole{0.0f, 0.0f, 1.0f, 1.0f};
constexpr rhi::Color kWhite{1.0f, 1.0f, 1.0f, 1.0f};

struct Fixture {
    std::unique_ptr<rhi::Device> device =
        null::create_null_external_texture_device(rhi::DeviceDesc{});
    std::unique_ptr<rhi::Pipeline> pipeline = make_pipeline(false);
    std::unique_ptr<rhi::Pipeline> nv12_pipeline = make_pipeline(true);
    std::unique_ptr<rhi::Texture> white = device->create_texture(rhi::TextureDesc{{1, 1}});
    std::unique_ptr<rhi::ExternalTexture> bgra = import(rhi::ExternalTextureFormat::Bgra8Unorm);
    std::unique_ptr<rhi::ExternalTexture> nv12 = import(rhi::ExternalTextureFormat::Nv12);
    std::unique_ptr<rhi::RenderTarget> target =
        device->create_render_target(rhi::RenderTargetDesc{{64, 64}});
    gpu::Batched2DRenderer renderer{*device, *pipeline, *white};
    std::unique_ptr<rhi::CommandList> list;

    std::unique_ptr<rhi::Pipeline> make_pipeline(bool nv12_sampled) const {
        rhi::PipelineDesc desc;
        desc.storage_buffer = true;
        desc.nv12_sampled = nv12_sampled;
        return device->create_pipeline(desc);
    }
    std::unique_ptr<rhi::ExternalTexture> import(rhi::ExternalTextureFormat format) const {
        rhi::ExternalTextureDesc desc;
        desc.handle_type = rhi::ExternalHandleType::D3D11Texture;
        desc.handle = 1;
        desc.fence_type = rhi::ExternalFenceType::D3D12Fence;
        desc.fence_handle = 2;
        desc.extent = {32, 32};
        desc.format = format;
        return std::move(*device->import_external_texture(desc));
    }
    void begin(const RedrawPlan* plan = nullptr) {
        list = device->create_command_list();
        rhi::RenderTargetDesc desc;
        desc.extent = {64, 64};
        if (plan != nullptr) {
            desc.load_op = rhi::LoadOp::Load;
            renderer.begin_damaged(*list, *target, desc, *plan);
        } else {
            renderer.begin(*list, *target, desc);
        }
    }
    [[nodiscard]] const null::NullCommandStats& stats() const {
        return dynamic_cast<const null::NullCommandList&>(*list).stats();
    }
};

void test_refusals() {
    Fixture f;
    expect(!f.renderer.push_external_texture({0, 0, 8, 8}, *f.bgra, kWhole, kWhite),
           "outside a frame nothing is recorded");
    f.begin();
    expect(!f.renderer.push_external_texture({0, 0, 8, 8}, *f.nv12, kWhole, kWhite),
           "NV12 needs its pipeline");
    expect(!f.renderer.push_external_texture({100, 100, 8, 8}, *f.bgra, kWhole, kWhite),
           "a quad outside the target is refused");
    f.renderer.end();
    expect(f.stats().external_textures_used.empty() && f.stats().external_texture_binds == 0,
           "a refused quad leaves the list without the texture");
    bool rejected = false;
    try {
        f.renderer.set_nv12_pipeline(f.pipeline.get());
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    expect(rejected, "a pipeline that does not sample NV12 is rejected");
}

// rect, NV12, rect, BGRA, rect: five draws, and each rect after an external quad binds the white
// texture again because the external one took the slot.
void test_batches() {
    Fixture f;
    f.renderer.set_nv12_pipeline(f.nv12_pipeline.get());
    f.begin();
    f.renderer.push_rect({0, 0, 8, 8}, kWhite);
    expect(f.renderer.push_external_texture({8, 0, 8, 8}, *f.nv12, kWhole, kWhite), "NV12 quad");
    f.renderer.push_rect({16, 0, 8, 8}, kWhite);
    expect(f.renderer.push_external_texture({24, 0, 8, 8}, *f.bgra, kWhole, kWhite), "BGRA quad");
    f.renderer.push_rect({32, 0, 8, 8}, kWhite);
    f.renderer.end();
    const null::NullCommandStats& stats = f.stats();
    std::vector<Kind> binds;
    std::ranges::copy_if(stats.command_order, std::back_inserter(binds), [](Kind kind) {
        return kind == Kind::BindTexture || kind == Kind::BindExternalTexture || kind == Kind::Draw;
    });
    const std::vector<Kind> expected{
        Kind::BindTexture, Kind::Draw, Kind::BindExternalTexture, Kind::Draw,
        Kind::BindTexture, Kind::Draw, Kind::BindExternalTexture, Kind::Draw,
        Kind::BindTexture, Kind::Draw};
    expect(binds == expected, "every quad binds its own image, in paint order");
    expect(stats.external_texture_records.size() == 2 &&
               stats.external_texture_records[0].format == rhi::ExternalTextureFormat::Nv12 &&
               stats.external_texture_records[1].format == rhi::ExternalTextureFormat::Bgra8Unorm,
           "both imports were bound with a matching pipeline");
    expect(stats.external_textures_used.size() == 2, "both imports are used by the list");
}

// Two damage regions whose bounding box holds the quad while neither region touches it: the draw is
// dropped, but push said true, so the list must still carry the caller's fence edges.
void test_damage_keeps_the_use() {
    Fixture f;
    RedrawPlan plan;
    plan.full_redraw = false;
    plan.scissors = {rhi::Scissor{0, 0, 8, 8}, rhi::Scissor{56, 56, 8, 8}};
    f.begin(&plan);
    f.renderer.push_scissor({24, 24, 8, 8});
    expect(f.renderer.push_external_texture({24, 24, 8, 8}, *f.bgra, kWhole, kWhite),
           "the quad is inside the damage bounds");
    f.renderer.pop_scissor();
    f.renderer.end();
    expect(f.stats().external_texture_binds == 0, "no region draws it");
    expect(f.stats().external_textures_used.size() == 1, "the list still uses the texture");
}

void record_nothing(void*, const fg::FrameGraphPassContext&) {}

void test_frame_graph_read() {
    Fixture f;
    fg::FrameGraph graph(fg::FrameGraphLimits{8, 8, 32, 8, 32, 32});
    fg::ResourceDesc video;
    video.kind = fg::ResourceKind::ExternalTexture;
    video.lifetime = fg::ResourceLifetime::Imported;
    video.extent = {32, 32};
    const fg::ResourceId id = *graph.add_resource(video);
    const std::array reads{fg::ResourceAccess{id, fg::ResourceState::ShaderRead}};
    fg::PassDesc pass;
    pass.name = "paint";
    pass.kind = fg::PassKind::Custom;
    pass.side_effect = true;
    pass.reads = reads;
    pass.record = &record_nothing;
    expect(graph.add_pass(pass).has_value(), "a pass may read an external texture");

    fg::CompiledFrameGraph plan(fg::FrameGraphLimits{8, 8, 32, 8, 32, 32});
    expect(plan.compile(graph, fg::CompileDesc{}).has_value(), "the graph compiles");
    std::array<rhi::ResourceStateTransition, 32> scratch{};
    f.list = f.device->create_command_list();
    std::array<fg::FrameGraphResourceBinding, 1> bindings{};
    expect(!fg::record_frame_graph(plan, *f.list, bindings, scratch), "an unbound import refuses");
    bindings[0].external = f.nv12.get();
    expect(fg::record_frame_graph(plan, *f.list, bindings, scratch), "the import records");
    expect(f.stats().external_textures_used ==
               std::vector<const rhi::ExternalTexture*>{f.nv12.get()},
           "the declared read makes the list use the texture");
}

void test_transition_rules() {
    Fixture f;
    f.list = f.device->create_command_list();
    rhi::ResourceStateTransition write;
    write.external = f.bgra.get();
    write.after = rhi::ResourceState::StorageWrite;
    bool rejected = false;
    try {
        f.list->transition_resources({&write, 1});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    expect(rejected, "an external texture cannot become writable");
}

} // namespace

int main() {
    try {
        test_refusals();
        test_batches();
        test_damage_keeps_the_use();
        test_frame_graph_read();
        test_transition_rules();
    } catch (const std::exception& error) {
        expect(false, error.what());
    }
    return failures == 0 ? 0 : 1;
}
