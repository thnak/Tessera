#pragma once

#include "paint_cache_test_support.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/canvas/canvas_host.hpp"
#include "tessera/ui/canvas/canvas_surface.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"
#include "tessera/ui/paint/paint_cache.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/subtree_paint_cache.hpp"
#include "tessera/ui/scene/node_builder.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace canvas_texture_support {

namespace canvas = tessera::ui::canvas;
namespace rhi = tessera::rendering::rhi;
using namespace paint_cache_test;
using tessera::ui::has_flag;
using tessera::ui::paint::Batched2DSink;
using tessera::ui::paint::ClippedPaintSink;

// One letter per bridge emit: F = fill_rect (background/border), T = the texture composite,
// C = a mode-(a) marker rect, so the order is the subject of the test (the canvas_surface
// F/C pin, extended). Clips record their depth at the T, like the overflow-clip check there.
class OrderSink final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const Color& color) override {
        (void)rect;
        order += (color.r > 0.9f && color.g < 0.1f && color.b < 0.1f) ? 'C' : 'F';
        if (order.back() == 'C') {
            clip_depth_at_canvas = clip_depth;
            canvas_rect = rect;
        }
    }
    void fill_rounded_rect(const Rect&, const Color&, float) override {
        order += 'R';
    }
    void push_clip(const RoundedClip& clip) override {
        ++clip_depth;
        last_clip = clip.rect;
    }
    void pop_clip() override {
        --clip_depth;
    }
    void draw_texture(const TextureDraw& draw) override {
        order += 'T';
        clip_depth_at_texture = clip_depth;
        texture_draw = draw;
        texture_draws.push_back(draw);
    }
    [[nodiscard]] bool supports_transform() const override {
        return false; // axis-aligned boxes only; the border box is the sink space
    }

    std::string order;
    int clip_depth = 0;
    int clip_depth_at_canvas = -1;
    int clip_depth_at_texture = -1;
    Rect last_clip{};
    Rect canvas_rect{};
    TextureDraw texture_draw{};
    std::vector<TextureDraw> texture_draws;
};

// A derived mode-(b) surface over the null device: the texture is a real null-backend
// Texture owned by the fake library, swapped/recreated explicitly by the test. Records
// every host observation so the resize/loss rules are assertable.
class TextureSurface final : public canvas::CanvasSurface {
public:
    explicit TextureSurface(rhi::Texture* texture)
        : texture_(texture) {}

    canvas::CanvasTextureFrame
    texture_frame(const canvas::CanvasDrawContext& context) const override {
        ++texture_calls;
        last_context = context;
        canvas::CanvasTextureFrame frame;
        frame.texture = texture_;
        frame.uv = uv_;
        frame.texel_width = texel_width_;
        frame.texel_height = texel_height_;
        return frame;
    }

    void draw(tessera::ui::paint::PaintSink& sink,
              const canvas::CanvasDrawContext& context) const override {
        ++draw_calls;
        sink.fill_rect(context.bounds, Color{1.0f, 0.0f, 0.0f, 1.0f}); // the mode-(a) 'C' marker
    }

    void on_bounds_changed(const canvas::CanvasDrawContext& context) override {
        ++bounds_calls;
        last_bounds = context.bounds;
        last_bounds_opacity = context.opacity;
    }

    bool advance(double) override {
        // The off-frame render: swap to the prepared texture, then report settled. The
        // host damages the node when this returns true (the tick path re-queries).
        if (pending_texture_ != nullptr) {
            texture_ = pending_texture_;
            pending_texture_ = nullptr;
            return true;
        }
        return false;
    }

    void simulate_loss() {
        texture_ = nullptr; // the device took the texture; the next paint sees null
    }
    void recreate(rhi::Texture* fresh) {
        texture_ = fresh; // the library rebuilt on the new device; invalidate resumes us
    }
    void prepare_swap(rhi::Texture* next) {
        pending_texture_ = next;
    }
    void set_uv(rhi::Rect uv) {
        uv_ = uv;
    }
    void set_texels(float w, float h) {
        texel_width_ = w;
        texel_height_ = h;
    }
    [[nodiscard]] rhi::Texture* current() const {
        return texture_;
    }

    mutable int texture_calls = 0;
    mutable int draw_calls = 0;
    int bounds_calls = 0;
    mutable canvas::CanvasDrawContext last_context{};
    Rect last_bounds{};
    float last_bounds_opacity = -1.0f;

private:
    rhi::Texture* texture_ = nullptr;
    rhi::Texture* pending_texture_ = nullptr;
    rhi::Rect uv_{0.0f, 0.0f, 1.0f, 1.0f};
    float texel_width_ = 0.0f;
    float texel_height_ = 0.0f;
};

struct Scene {
    Node root{1};
    Node* canvas_node = nullptr;
    Node* cover = nullptr;
    CountingStyles styles;
    canvas::CanvasHost host;

    Scene() {
        root.set_bounds({0, 0, 200, 100});
        canvas_node = &root.add_child(std::make_unique<Node>(2));
        canvas_node->set_element_kind(tessera::ui::ElementKind::Canvas);
        canvas_node->set_bounds({10, 10, 64, 32});
        cover = &root.add_child(std::make_unique<Node>(3));
        cover->set_bounds({40, 10, 64, 32});
        styles.set(1, styled({{"background-color", "#101010"}}));
        styles.set(2, styled({{"background-color", "#202020"},
                              {"overflow-x", "hidden"},
                              {"overflow-y", "hidden"}}));
        styles.set(3, styled({{"background-color", "#00ff00"}}));
    }

    void settle() {
        clear_all(root);
    }
};

PaintContext hooked(Scene& s) {
    PaintContext context;
    context.node_hook = &s.host;
    return context;
}

std::string paint(Scene& s, OrderSink& sink) {
    (void)paint_scene(s.root, s.styles, sink, hooked(s));
    return sink.order;
}

bool near(double a, double b) {
    return std::fabs(a - b) < 1e-9;
}

bool nearf(float a, float b) {
    return std::fabs(a - b) < 1e-6f;
}

class Fixture {
public:
    Fixture() {
        device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
        tex_a = device->create_texture(rhi::TextureDesc{{64, 32}});
        tex_b = device->create_texture(rhi::TextureDesc{{128, 64}});
    }

    std::unique_ptr<rhi::Device> device;
    std::unique_ptr<rhi::Texture> tex_a;
    std::unique_ptr<rhi::Texture> tex_b;
};

} // namespace canvas_texture_support
