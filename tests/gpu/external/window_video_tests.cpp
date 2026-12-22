// SPDX-License-Identifier: MIT
//
// A decoder's NV12 picture in a real window (issue #1302, Windows): a paint hook imports a D3D11
// producer's texture on `WindowHost::video_device()` and draws it through the window's own sink.
// The renderer must take the quad in the first frame and again after an injected device loss, which
// is when the NV12 program has to be created anew. A hidden window; no pixels are read.

#include "d3d11_producer.hpp"
#include "tessera/app/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/external_texture_source.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/paint/texture_draw.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "vulkan_internal.hpp"
#include "yuv_reference.hpp"

#include <cstdint>
#include <exception>
#include <memory>

namespace {

using namespace tessera::testing::external;
namespace app = tessera::app;
namespace paint = tessera::ui::paint;
namespace vulkan = tessera::rendering::vulkan;

int failures = 0;

bool expect(bool condition, const char* what) {
    if (!condition) {
        tessera::testing::err() << "window_video: FAIL " << what << "\n";
        ++failures;
    }
    return condition;
}

// The part of a `Video` surface this test needs: one picture, imported again after a loss.
class Picture final : public paint::NodePaintHook, private paint::ExternalTextureSource {
public:
    Picture(app::WindowHost& window, D3d11Producer& producer)
        : window_(window),
          producer_(producer) {}

    void paint_node_content(const tessera::ui::Node& node, const rhi::Rect& box, float,
                            paint::PaintSink& sink) const override {
        if (&node == &window_.host().root_node()) {
            const_cast<Picture*>(this)->draw(box, sink);
        }
    }
    void on_device_lost() override {
        texture_.reset();
        ++losses;
    }

    int sampled = 0;
    int losses = 0;

private:
    void draw(const rhi::Rect& box, paint::PaintSink& sink) {
        rhi::Device* const device = window_.video_device();
        if (texture_ == nullptr && device != nullptr) {
            if (auto imported = device->import_external_texture(producer_.desc())) {
                texture_ = std::move(*imported);
            }
        }
        paint::TextureDraw quad;
        quad.rect = box;
        quad.external = this;
        sink.draw_texture(quad);
    }
    [[nodiscard]] rhi::ExternalTexture* external_texture() noexcept override {
        return texture_.get();
    }
    void external_texture_sampled() noexcept override {
        texture_->acquire(sync_);
        sync_ = texture_->release();
        ++sampled;
    }

    app::WindowHost& window_;
    D3d11Producer& producer_;
    std::unique_ptr<rhi::ExternalTexture> texture_;
    std::uint64_t sync_ = 1;
};

int run() {
    tessera::ui::Node root(1);
    app::WindowOptions options;
    options.title = "Tessera window video";
    options.width = 320;
    options.height = 200;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    app::WindowHost window(root, tessera::ui::style::compile_stylesheet(""), options);
    auto* const device =
        window.available() ? dynamic_cast<vulkan::VulkanDevice*>(window.device()) : nullptr;
    if (device == nullptr || !device->external_texture_caps().nv12_sampling) {
        tessera::testing::out() << "window_video: skipped (no window with NV12 interop)\n";
        return 0;
    }
    auto producer = D3d11Producer::create(device->external_texture_caps().adapter_luid,
                                          rhi::ExternalTextureFormat::Nv12, {64, 48},
                                          !device->external_texture_caps().nv12);
    if (!expect(producer != nullptr, "the producer starts")) {
        return 1;
    }
    producer->write(nv12_pattern(64, 48, 1));
    producer->signal(1);

    Picture picture(window, *producer);
    expect(window.host().add_node_paint_hook(picture), "the hook is added");
    const app::WindowFrameStats first = window.run(1);
    expect(first.presented >= 1 && picture.sampled >= 1, "the first frame draws the picture");

    const int before = picture.sampled;
    device->inject_fault_for_testing(vulkan::InjectedDeviceFault::DeviceLostOnAcquire);
    const app::WindowFrameStats after = window.run(2);
    expect(after.recovered >= 1 && picture.losses >= 1, "the device was lost and recovered");
    expect(picture.sampled > before, "the recovered window draws the picture again");
    (void)window.host().remove_node_paint_hook(picture);
    if (failures == 0) {
        tessera::testing::out() << "window_video: ok (sampled " << picture.sampled << ")\n";
    }
    return failures == 0 ? 0 : 1;
}

} // namespace

int main() {
    try {
        return run();
    } catch (const std::exception& error) {
        expect(false, error.what());
        return 1;
    }
}
