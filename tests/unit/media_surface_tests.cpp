// SPDX-License-Identifier: MIT
//
// The `surface` part of `Video` (issue #1302): importing the provider's textures once per slot,
// the fence handshake, the fit and crop of the quad, the poster rules, and device loss.

#include "media_view_test_support.hpp"
#include "tessera/ui/paint/paint_hook_mux.hpp"

using namespace media_view_test;

namespace {

namespace gpu = tessera::rendering::gpu;

bool near(float a, float b) {
    return std::fabs(a - b) < 1e-3F;
}

void pictures_replace_the_poster() {
    Scene s;
    s.binding.set_poster("cover.png");
    s.mount();
    DrawSink sink;
    s.paint(sink, {0.0F, 0.0F, 640.0F, 360.0F});
    expect(sink.draws.empty() && s.part("poster").visible(), "the poster before the first picture");
    s.binding.play();
    s.run(0.1);
    s.paint(sink, {0.0F, 0.0F, 640.0F, 360.0F});
    expect(sink.draws.size() == 1 && sink.draws[0].external != nullptr &&
               !s.part("poster").visible(),
           "then the picture");
    s.run(5.0);
    expect(s.textures().imports <= 8, "a slot is imported once, not once per picture");
    expect(s.provider->counters().slots_reused > 20, "and the slots go round");
}

void repaints_when_the_picture_changes() {
    Scene s;
    s.mount();
    s.binding.play();
    s.run(0.2);
    int dirty = 0;
    for (int i = 0; i < 20; ++i) {
        s.root->clear_subtree_dirty(ui::Dirty::All);
        s.run(0.05);
        dirty += ui::has_flag(s.part("surface").dirty(), ui::Dirty::Paint) ? 1 : 0;
    }
    expect(dirty >= 9 && dirty <= 11, "ten pictures in a second are ten repaints, not twenty");
}

void fence_values_go_forward() {
    Scene s;
    s.mount();
    s.binding.play();
    s.run(0.1);
    DrawSink sink;
    std::uint64_t last = 0;
    for (int i = 0; i < 3; ++i) {
        s.paint(sink, {0.0F, 0.0F, 64.0F, 36.0F});
        expect(s.textures().acquires == s.textures().releases, "acquire and release pair up");
        const std::uint64_t value = s.binding.player()->frame_sync_value();
        expect(value > last || last == 0, "each sampling raises the value the decoder waits for");
        last = value;
    }
}

void fit() {
    Scene s;
    s.mount();
    s.binding.play();
    s.run(0.1);
    DrawSink sink;
    s.paint(sink, {0.0F, 0.0F, 640.0F, 640.0F});
    expect(near(sink.draws.back().rect.y, 140.0F) && near(sink.draws.back().rect.height, 360.0F),
           "contain letterboxes");
    s.binding.set_fit("cover");
    s.paint(sink, {0.0F, 0.0F, 640.0F, 640.0F});
    expect(near(sink.draws.back().rect.height, 640.0F) && sink.draws.back().uv.width < 0.6F,
           "cover crops");
    s.binding.set_fit("fill");
    s.paint(sink, {0.0F, 0.0F, 640.0F, 640.0F});
    expect(near(sink.draws.back().uv.width, sink.draws.back().uv.height) ||
               sink.draws.back().uv.width > 0.9F,
           "fill stretches");
}

// A phone's portrait clip: stored 640x360, upright 360x640.
void turned_pictures() {
    struct Case {
        gpu::QuarterTurn turn;
        rhi::Rect top_half; // where "cover" finds the upper half of the upright picture
    };
    // In a box as wide as the picture and half as tall, "cover" shows the middle half of the
    // upright height; a box twice as tall shows the middle quarter of its width.
    for (const Case& c : {Case{gpu::QuarterTurn::Cw90, {0.25F, 0.0F, 0.5F, 1.0F}},
                          Case{gpu::QuarterTurn::Cw270, {0.25F, 0.0F, 0.5F, 1.0F}},
                          Case{gpu::QuarterTurn::Cw180, {0.0F, 0.25F, 1.0F, 0.5F}}}) {
        FakeSourceSpec spec = movie();
        spec.turn = c.turn;
        Scene s(MediaElementKind::Video, spec);
        s.mount();
        s.binding.play();
        s.run(0.1);
        const bool swapped = gpu::swaps_axes(c.turn);
        const float width = swapped ? 360.0F : 640.0F;
        const float height = swapped ? 640.0F : 360.0F;
        expect(s.binding.player()->info().width == static_cast<int>(width),
               "the player reports the upright size");
        bool shaped = false;
        for (const auto& declaration : s.part("surface").inline_style()) {
            shaped = shaped || (declaration.property() == ui::style::PropertyId::AspectRatio &&
                                near(declaration.typed().as_float(), width / height));
        }
        expect(shaped, "and the layout gets its shape");
        DrawSink sink;
        s.paint(sink, {0.0F, 0.0F, 640.0F, 640.0F});
        const ui::paint::TextureDraw contain = sink.draws.back();
        const float scale = 640.0F / std::max(width, height);
        expect(contain.turn == c.turn && near(contain.rect.width, width * scale) &&
                   near(contain.rect.height, height * scale) && near(contain.uv.width, 1.0F) &&
                   near(contain.uv.height, 1.0F),
               "contain fits the upright shape");
        s.binding.set_fit("cover");
        s.paint(sink, {0.0F, 0.0F, width, height / 2.0F});
        const rhi::Rect uv = sink.draws.back().uv;
        expect(near(uv.x, c.top_half.x) && near(uv.y, c.top_half.y) &&
                   near(uv.width, c.top_half.width) && near(uv.height, c.top_half.height),
               "cover crops along the upright axes");
    }
}

void device_loss() {
    Scene s;
    s.binding.set_poster("cover.png");
    s.mount();
    s.binding.play();
    s.run(0.1);
    ui::paint::PaintHookMux mux;
    expect(mux.add(*s.host), "the host is a paint hook");
    const std::uint32_t imports = s.textures().imports;
    mux.on_device_lost();
    DrawSink sink;
    s.paint(sink, {0.0F, 0.0F, 64.0F, 36.0F});
    expect(sink.draws.empty(), "nothing of the lost device is drawn");
    std::unique_ptr<rhi::Device> lost = std::move(s.device);
    s.run_due();
    expect(s.part("poster").visible(), "the poster is back");
    s.device = null::create_null_external_texture_device(rhi::DeviceDesc{});
    s.run(0.1);
    s.paint(sink, {0.0F, 0.0F, 64.0F, 36.0F});
    expect(sink.draws.size() == 1 && imports >= 1, "and goes with the next picture");
    lost.reset();
}

void unsupported_pictures_keep_the_poster() {
    FakeSourceSpec spec = movie();
    spec.frame_format = rhi::ExternalTextureFormat::Nv12;
    Scene s(MediaElementKind::Video, spec);
    s.device = null::create_null_device(rhi::DeviceDesc{});
    s.binding.set_poster("cover.png");
    s.mount();
    s.binding.play();
    s.run(0.5);
    DrawSink sink;
    s.paint(sink, {0.0F, 0.0F, 64.0F, 36.0F});
    expect(sink.draws.empty() && s.part("poster").visible() && s.binding.player()->state().playing,
           "sound plays under the poster when the device cannot sample the pictures");
}

// A provider without shared textures (Linux): the surface uploads the pixels into one texture.
void pictures_in_memory_are_uploaded() {
    FakeSourceSpec spec = movie();
    spec.cpu_pictures = true;
    Scene s(MediaElementKind::Video, spec);
    s.mount();
    s.binding.play();
    s.run(0.1);
    DrawSink sink;
    s.paint(sink, {0.0F, 0.0F, 640.0F, 640.0F});
    expect(sink.draws.size() == 1 && sink.draws[0].external == nullptr &&
               sink.draws[0].texture != nullptr && !s.part("poster").visible(),
           "a picture from memory is drawn as a texture");
    const rhi::Texture* const texture = sink.draws[0].texture;
    expect(texture->extent().width == 640 && texture->extent().height == 360 &&
               near(sink.draws[0].rect.height, 360.0F) && near(sink.draws[0].uv.width, 1.0F),
           "of the picture's size, fitted like any other");
    s.run(2.0);
    s.paint(sink, {0.0F, 0.0F, 640.0F, 640.0F});
    expect(sink.draws.back().texture == texture, "the texture is written again, not recreated");
    expect(s.textures().imports == 0, "and nothing is imported");
}

} // namespace

int main() {
    pictures_in_memory_are_uploaded();
    pictures_replace_the_poster();
    repaints_when_the_picture_changes();
    fence_values_go_forward();
    fit();
    turned_pictures();
    device_loss();
    unsupported_pictures_keep_the_poster();
    return finish();
}
