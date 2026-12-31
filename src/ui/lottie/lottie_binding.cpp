// SPDX-License-Identifier: MIT

#include "lottie_binding_impl.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/resources.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/paint/texture_draw.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace tessera::ui::lottie {
namespace {

namespace rhi = rendering::rhi;
namespace path = rendering::path;

// The longest raster side: a frame is at most 16 MiB. A larger box stretches the picture.
constexpr float kMaxRasterSide = 2048.0F;
// Lottie nodes are built by the engine, not the compiler; their ids only need to be distinct.
NodeId g_next_node_id = 0x4C4F545400000000ULL;

} // namespace

void LottieBinding::Impl::paint_node_content(const Node& node, const rhi::Rect& border_box, float opacity,
                        paint::PaintSink& sink) const {
    if (&node != host || !loaded || !node.visible() || border_box.width <= 0.0F ||
        border_box.height <= 0.0F || content.device == nullptr) {
        return;
    }
    rhi::Device* const device = content.device(content.context);
    if (device == nullptr) {
        return;
    }
    float scale = 1.0F;
    if (services.layout != nullptr) {
        if (const auto info = services.layout->find(node)) {
            scale = info->dpi_scale;
        }
    }
    const auto side = [scale](float logical) {
        return static_cast<std::uint32_t>(
            std::clamp(std::ceil(logical * scale), 1.0F, kMaxRasterSide));
    };
    const std::uint32_t width = side(border_box.width);
    const std::uint32_t height = side(border_box.height);
    if (width != want_width || height != want_height) {
        want_width = width;
        want_height = height;
        wake(last_now_s); // the tick posts the raster
    }
    // The last finished frame, stretched if the box has changed since.
    rhi::Texture* const texture = raster.texture(*device);
    if (texture == nullptr) {
        return;
    }
    paint::TextureDraw draw;
    draw.rect = border_box;
    draw.texture = texture;
    draw.uv = {0.0F, 0.0F, 1.0F, 1.0F};
    draw.tint = {1.0F, 1.0F, 1.0F, std::clamp(opacity, 0.0F, 1.0F)};
    sink.draw_texture(draw);
}

LottieBinding::LottieBinding()
    : impl_(std::make_unique<Impl>()) {}

LottieBinding::~LottieBinding() = default;

void LottieBinding::build(Node& host) {
    Impl& impl = *impl_;
    impl.forget_node();
    impl.host = &host;
    // A named animation is an image; one without a name is decoration (AR1, AR2).
    const auto attributes = host.aria_attributes();
    const bool named = std::ranges::any_of(attributes, [](const AriaAttribute& pair) {
        return pair.name == "aria-label" && !pair.value.empty();
    });
    if (named) {
        if (host.role_kind() == AriaRole::Generic) {
            host.set_role(AriaRole::Image);
        }
    } else {
        (void)host.set_aria(AriaKey::Hidden, "true");
    }
    auto sentinel = std::make_unique<Impl::Sentinel>(g_next_node_id++, impl);
    sentinel->set_element_kind("View");
    impl.sentinel = sentinel.get();
    (void)host.add_child(std::move(sentinel));
    impl.changed();
}

void LottieBinding::on(LottieEventKind event, Handler handler, void* context) {
    impl_->routes[static_cast<std::size_t>(event)] = {handler, context};
}

void LottieBinding::set_src(std::string_view asset) {
    if (impl_->src != asset) {
        impl_->src = asset;
        impl_->load_due = true;
        impl_->changed();
    }
}

void LottieBinding::set_playing(bool playing) {
    if (impl_->playing != playing) {
        impl_->playing = playing;
        impl_->playback.set_playing(playing);
        impl_->counting = false;
        impl_->mark_dirty();
        impl_->changed();
    }
}

void LottieBinding::set_default_playing(bool playing) {
    impl_->default_playing = playing; // the initial state: a later change is not a command
}

void LottieBinding::set_loop(bool loop) {
    if (impl_->loop != loop) {
        impl_->loop = loop;
        impl_->playback.set_loop(loop);
        impl_->changed();
    }
}

void LottieBinding::set_speed(double speed) {
    if (impl_->speed != speed) {
        impl_->speed = speed;
        impl_->playback.set_speed(speed);
        impl_->changed();
    }
}

void LottieBinding::set_segment_start(double frame) {
    if (impl_->segment_start != frame) {
        impl_->segment_start = frame;
        impl_->apply_range();
        impl_->mark_dirty();
        impl_->changed();
    }
}

void LottieBinding::set_segment_end(double frame) {
    if (impl_->segment_end != frame) {
        impl_->segment_end = frame;
        impl_->apply_range();
        impl_->mark_dirty();
        impl_->changed();
    }
}

void LottieBinding::set_marker(std::string_view name) {
    if (impl_->marker != name) {
        impl_->marker = name;
        impl_->apply_range();
        impl_->mark_dirty();
        impl_->changed();
    }
}

void LottieBinding::set_fit(std::string_view fit) {
    const path::LottieFit next = fit == "cover"  ? path::LottieFit::cover
                                 : fit == "fill" ? path::LottieFit::fill
                                                 : path::LottieFit::contain;
    if (impl_->fit != next) {
        impl_->fit = next;
        impl_->mark_dirty();
        impl_->changed();
    }
}

void LottieBinding::attach(const behavior::Services& services) {
    impl_->attach(services);
}

void LottieBinding::tick(double now_s) {
    impl_->tick(now_s);
}

void LottieBinding::detach() {
    impl_->detach();
}

std::optional<double> LottieBinding::frame() const noexcept {
    if (!impl_->loaded) {
        return std::nullopt;
    }
    return impl_->playback.frame();
}

std::optional<path::LottieError> LottieBinding::error() const noexcept {
    return impl_->failure;
}

const paint::NodePaintHook& LottieBinding::paint_hook() const noexcept {
    return *impl_;
}

} // namespace tessera::ui::lottie
