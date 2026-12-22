// SPDX-License-Identifier: MIT
//
// The two halves of a video picture together (issue #1302): the `surface` of a `Video` paints
// through the real `Batched2DSink` and `Batched2DRenderer`. The sink finds the renderer's entry
// point at compile time, so only a test that counts recorded draws notices when it stops matching.

#include "media_view_test_support.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"

using namespace media_view_test;

namespace {

namespace gpu = tessera::rendering::gpu;

struct Renderer {
    rhi::Device& device;
    std::unique_ptr<rhi::Pipeline> pipeline = make_pipeline(false);
    std::unique_ptr<rhi::Pipeline> nv12_pipeline = make_pipeline(true);
    std::unique_ptr<rhi::Texture> white = device.create_texture(rhi::TextureDesc{{1, 1}});
    std::unique_ptr<rhi::RenderTarget> target =
        device.create_render_target(rhi::RenderTargetDesc{{640, 360}});
    gpu::Batched2DRenderer renderer{device, *pipeline, *white};
    ui::paint::Batched2DSink sink{renderer};
    std::unique_ptr<rhi::CommandList> list = nullptr;

    [[nodiscard]] std::unique_ptr<rhi::Pipeline> make_pipeline(bool nv12) const {
        rhi::PipelineDesc desc;
        desc.storage_buffer = true;
        desc.nv12_sampled = nv12;
        return device.create_pipeline(desc);
    }
    // Paints the surface `times` in one list and returns what the list recorded.
    const null::NullCommandStats& frame(Scene& scene, int times = 1) {
        list = device.create_command_list();
        rhi::RenderTargetDesc desc;
        desc.extent = {640, 360};
        renderer.begin(*list, *target, desc);
        for (int i = 0; i < times; ++i) {
            scene.host->paint_node_content(scene.part("surface"), {0.0F, 0.0F, 640.0F, 360.0F},
                                           1.0F, sink);
        }
        renderer.end();
        return dynamic_cast<const null::NullCommandList&>(*list).stats();
    }
};

FakeSourceSpec nv12_movie() {
    FakeSourceSpec spec = movie();
    spec.frame_format = rhi::ExternalTextureFormat::Nv12;
    return spec;
}

void a_picture_is_drawn() {
    Scene s(MediaElementKind::Video, nv12_movie());
    s.mount();
    s.binding.play();
    s.run(0.1);
    Renderer r{*s.device};
    r.renderer.set_nv12_pipeline(r.nv12_pipeline.get());
    const null::NullCommandStats& stats = r.frame(s);
    expect(stats.external_texture_binds == 1 && stats.external_textures_used.size() == 1,
           "the picture is one external draw");
    expect(s.textures().acquires == 1 && s.textures().releases == 1, "with one fence pair");
}

void two_quads_are_two_pairs() {
    Scene s(MediaElementKind::Video, nv12_movie());
    s.mount();
    s.binding.play();
    s.run(0.1);
    Renderer r{*s.device};
    r.renderer.set_nv12_pipeline(r.nv12_pipeline.get());
    const null::NullCommandStats& stats = r.frame(s, 2);
    expect(stats.external_texture_binds == 2 && stats.external_textures_used.size() == 1,
           "two draws of one texture");
    expect(s.textures().acquires == 2 && s.textures().releases == 2, "one pair for each");
}

// A pair for a quad that was not recorded would never be signalled, and the decoder would wait
// for its slot for ever.
void a_refused_picture_has_no_fence_pair() {
    Scene s(MediaElementKind::Video, nv12_movie());
    s.mount();
    s.binding.play();
    s.run(0.1);
    Renderer r{*s.device};
    expect(r.frame(s).external_texture_binds == 0, "no NV12 program, no draw");
    expect(s.textures().acquires == 0 && s.textures().releases == 0, "and no fence pair");
}

} // namespace

int main() {
    a_picture_is_drawn();
    two_quads_are_two_pairs();
    a_refused_picture_has_no_fence_pair();
    return finish();
}
