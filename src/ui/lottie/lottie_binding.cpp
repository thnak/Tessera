// SPDX-License-Identifier: MIT

#include "lottie_raster.hpp"
#include "tessera/rendering/path/lottie_animation.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/resources.hpp"
#include "tessera/ui/behavior/content_host.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/lottie/lottie_binding.hpp"
#include "tessera/ui/lottie/lottie_playback.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/texture_draw.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <utility>

namespace tessera::ui::lottie {
namespace {

namespace rhi = rendering::rhi;
namespace path = rendering::path;

// The longest raster side. A larger box stretches the picture.
constexpr float kMaxRasterSide = 2048.0F;
// The most time one tick may add beyond the frame it was asked for: a stalled or occluded window
// resumes where it was instead of jumping.
constexpr double kMaxStep = 0.25;
constexpr double kNever = std::numeric_limits<double>::infinity();
// Lottie nodes are built by the engine, not the compiler; their ids only need to be distinct.
NodeId g_next_node_id = 0x4C4F545400000000ULL;

} // namespace

struct LottieBinding::Impl final : paint::NodePaintHook {
    // The first child of the element. It dies with the scene around it, which is how the binding
    // learns that a removed branch took its node.
    class Sentinel final : public Node {
    public:
        Sentinel(NodeId id, Impl& impl)
            : Node(id),
              impl_(&impl) {}
        ~Sentinel() override {
            if (impl_ != nullptr) {
                impl_->sentinel = nullptr;
                impl_->host = nullptr;
            }
        }
        void forget() noexcept {
            impl_ = nullptr;
        }

    private:
        Impl* impl_;
    };

    struct Route {
        Handler handler = nullptr;
        void* context = nullptr;
    };

    Node* host = nullptr;
    Sentinel* sentinel = nullptr;
    behavior::Services services;
    behavior::ContentHost content;
    bool attached = false;

    std::string src;
    std::string marker;
    std::optional<bool> playing;
    bool default_playing = false;
    bool loop = false;
    double speed = 1.0;
    std::optional<double> segment_start;
    std::optional<double> segment_end;
    path::LottieFit fit = path::LottieFit::contain;

    std::array<Route, 2> routes{};
    std::unique_ptr<path::LottieAnimation> animation;
    LottiePlayback playback;
    std::optional<path::LottieError> failure;
    bool load_due = false;
    bool report_error = false;
    bool report_complete = false;

    double last_now_s = 0.0;
    bool counting = false; // the previous tick ran the clock, so this one may add the time since

    // What paint last rasterized.
    mutable LottieRaster raster;

    ~Impl() override {
        detach();
        forget_node();
    }

    void forget_node() noexcept {
        if (sentinel != nullptr) {
            std::exchange(sentinel, nullptr)->forget();
        }
        host = nullptr;
    }

    void mark_dirty() {
        if (host != nullptr) {
            host->mark_dirty(Dirty::Paint | Dirty::Render);
        }
    }

    void wake(double at_s) const {
        if (attached) {
            services.deadline.request_deadline(this, at_s);
        }
    }

    // A prop changed outside a tick: ask for one.
    void changed() const {
        wake(last_now_s);
    }

    void fail(path::LottieError error) {
        failure = error;
        report_error = true;
        animation.reset();
        raster.reset();
        mark_dirty();
    }

    void apply_range() {
        if (animation == nullptr) {
            return;
        }
        const double total = animation->frame_count();
        double begin = 0.0;
        double end = total;
        const std::optional<path::LottieSegment> named =
            marker.empty() ? std::nullopt : animation->marker(marker);
        if (named) {
            begin = named->begin;
            end = named->end;
        } else {
            begin = std::clamp(segment_start.value_or(0.0), 0.0, total);
            end = std::clamp(segment_end.value_or(total), 0.0, total);
        }
        if (!(end > begin)) {
            begin = 0.0;
            end = total;
        }
        playback.set_range(begin, end, animation->frame_rate());
    }

    void load() {
        load_due = false;
        animation.reset();
        raster.reset();
        failure.reset();
        playback = LottiePlayback{};
        mark_dirty();
        if (content.asset == nullptr || content.device == nullptr) {
            fail(path::LottieError::unsupported);
            return;
        }
        auto loaded = path::LottieAnimation::load(content.asset(content.context, src));
        if (!loaded) {
            fail(loaded.error());
            return;
        }
        animation = std::move(*loaded);
        apply_range();
        playback.set_loop(loop);
        playback.set_speed(speed);
        playback.set_playing(playing.value_or(default_playing));
        counting = false;
    }

    // Under the window's root, rendered, and not scrolled or clipped out of it.
    [[nodiscard]] bool on_screen() const {
        if (host == nullptr) {
            return false;
        }
        const rhi::Rect box = host->world_bounds();
        float left = box.x;
        float top = box.y;
        float right = box.x + box.width;
        float bottom = box.y + box.height;
        const Node* top_node = host;
        for (const Node* node = host; node != nullptr; node = node->parent()) {
            if (!node->visible() || !node->rendered() ||
                (node->parent() != nullptr && node->parent()->parked())) {
                return false;
            }
            top_node = node;
            if (node == host ||
                (node->parent() != nullptr && !node->scrollable_x() && !node->scrollable_y())) {
                continue;
            }
            const rhi::Rect clip = node->world_bounds();
            left = std::max(left, clip.x);
            top = std::max(top, clip.y);
            right = std::min(right, clip.x + clip.width);
            bottom = std::min(bottom, clip.y + clip.height);
        }
        const bool under_root =
            content.root == nullptr || top_node == content.root(content.context);
        return under_root && right > left && bottom > top;
    }

    void tick(double now_s) {
        if (!attached) {
            return;
        }
        const double since = now_s - last_now_s;
        last_now_s = now_s;
        if (load_due && host != nullptr) {
            load();
        }
        if (animation != nullptr) {
            const double before = playback.frame();
            const bool reduced =
                content.reduced_motion != nullptr && content.reduced_motion(content.context);
            playback.set_reduced_motion(reduced);
            const bool visible = on_screen();
            if (visible && counting && since > 0.0) {
                const double limit = std::max(kMaxStep, playback.seconds_to_next_frame() + 0.05);
                report_complete = playback.advance(std::min(since, limit)) || report_complete;
            }
            counting = visible && playback.running();
            if (playback.frame() != before) {
                mark_dirty();
            }
        }
        deliver();
        arm(now_s);
    }

    void deliver() {
        const auto call = [this](LottieEventKind kind) {
            const Route route = routes[static_cast<std::size_t>(kind)];
            if (route.handler != nullptr) {
                route.handler(route.context);
            }
        };
        if (std::exchange(report_error, false)) {
            call(LottieEventKind::Error);
        }
        if (std::exchange(report_complete, false)) {
            call(LottieEventKind::Complete);
        }
    }

    void arm(double now_s) const {
        double at = kNever;
        if (report_error || report_complete || (load_due && host != nullptr)) {
            at = now_s;
        } else if (counting) {
            at = now_s + playback.seconds_to_next_frame();
        }
        wake(at);
    }

    void attach(const behavior::Services& host_services) {
        detach();
        services = host_services;
        content = services.content != nullptr ? *services.content : behavior::ContentHost{};
        attached = true;
        last_now_s = services.now_s;
        counting = false;
        load_due = true;
        if (content.add_paint_hook != nullptr) {
            (void)content.add_paint_hook(content.context, *this);
        }
        changed();
    }

    void detach() {
        if (!attached) {
            return;
        }
        wake(kNever);
        if (content.remove_paint_hook != nullptr) {
            content.remove_paint_hook(content.context, *this);
        }
        attached = false;
        services = {};
        content = {};
        animation.reset();
        raster.reset();
        mark_dirty();
    }

    void on_device_lost() override {
        raster.reset();
    }

    void paint_node_content(const Node& node, const rhi::Rect& border_box, float opacity,
                            paint::PaintSink& sink) const override {
        if (&node != host || animation == nullptr || !node.visible() || border_box.width <= 0.0F ||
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
        rhi::Texture* const texture =
            raster.update(*device, *animation, playback.frame(), fit, width, height);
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
};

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
    if (impl_->animation == nullptr) {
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
