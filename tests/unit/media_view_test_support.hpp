// SPDX-License-Identifier: MIT

#pragma once

#include "media_components_test_support.hpp"
#include "tessera/hal/manual_audio_output.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/ui/behavior/deadline_table.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/media/media_binding.hpp"
#include "tessera/ui/media/media_host.hpp"
#include "tessera/ui/paint/external_texture_source.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/paint/texture_draw.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace media_view_test {

namespace ui = tessera::ui;
namespace hal = tessera::hal;
namespace rhi = tessera::rendering::rhi;
namespace null = tessera::rendering::null;
using namespace media_components_test;

// Records what the surface draws, and samples it as the renderer does.
class DrawSink final : public ui::paint::PaintSink {
public:
    void fill_rect(const rhi::Rect&, const rhi::Color&) override {}
    void fill_rounded_rect(const rhi::Rect&, const rhi::Color&, float) override {}
    void draw_texture(const ui::paint::TextureDraw& draw) override {
        draws.push_back(draw);
        if (draw.external != nullptr && draw.external->external_texture() != nullptr) {
            draw.external->external_texture_sampled();
        }
    }
    std::vector<ui::paint::TextureDraw> draws;
};

inline FakeSourceSpec movie(std::string src = "movie.mp4", double duration = 200.0) {
    FakeSourceSpec spec = progressive(std::move(src), duration);
    spec.width = 640;
    spec.height = 360;
    spec.frame_rate = 10.0;
    spec.audio = hal::AudioFormat{48000, 2};
    spec.buffered_rate = 1000.0;
    return spec;
}

// One media element in a scene, driven the way `HostBehaviorBinding` drives a component: the
// deadline table decides when it ticks.
struct Scene {
    rt::ManualClock clock{100.0};
    hal::ManualAudioOutput audio;
    FakeMediaProvider* provider = nullptr;
    MediaService service{{.audio = &audio}};
    std::unique_ptr<rhi::Device> device =
        null::create_null_external_texture_device(rhi::DeviceDesc{});
    bool fullscreen = false;
    std::unique_ptr<MediaHost> host;
    ui::behavior::DeadlineTable deadlines;
    std::unique_ptr<ui::Node> root = std::make_unique<ui::Node>(1);
    ui::Node* element = nullptr;
    std::vector<std::string> log;
    MediaBinding binding;

    explicit Scene(MediaElementKind kind = MediaElementKind::Video, FakeSourceSpec spec = movie())
        : binding(kind) {
        auto fake = std::make_unique<FakeMediaProvider>();
        provider = fake.get();
        provider->add_source(std::move(spec));
        expect(service.add_provider("fake", std::move(fake)).has_value(), "the provider registers");
        MediaHostConfig config;
        config.device = [this] { return device.get(); };
        config.set_fullscreen = [this](bool on) { fullscreen = on; };
        config.fullscreen = [this] { return fullscreen; };
        host = std::make_unique<MediaHost>(service, clock, std::move(config));
        element = &root->add_child(std::make_unique<ui::Node>(2));
        binding.on(MediaEventKind::PlayingChange, &Scene::on_playing, this);
        binding.on(MediaEventKind::Ready, &Scene::on_ready, this);
        binding.on(MediaEventKind::Error, &Scene::on_error, this);
        binding.on(MediaEventKind::Seeked, &Scene::on_seeked, this);
    }
    ~Scene() {
        binding.detach();
    }

    static void note(void* self, std::string text) {
        static_cast<Scene*>(self)->log.push_back(std::move(text));
    }
    static void on_playing(void* self, const MediaEventInfo& event) {
        note(self, event.playing ? "play" : "pause");
    }
    static void on_ready(void* self, const MediaEventInfo& event) {
        note(self, "ready " + std::to_string(event.width));
    }
    static void on_error(void* self, const MediaEventInfo& event) {
        note(self, "error " + std::string(event.code));
    }
    static void on_seeked(void* self, const MediaEventInfo& event) {
        note(self, "seeked " + std::to_string(std::llround(event.position)));
    }
    [[nodiscard]] std::vector<std::string> take_log() {
        return std::exchange(log, {});
    }

    void mount(bool with_host = true) {
        binding.set_src("movie.mp4");
        binding.set_label("Trailer");
        binding.build(*element);
        attach(with_host);
        run_due();
    }
    void attach(bool with_host = true) {
        ui::behavior::Services services;
        services.media = with_host ? host.get() : nullptr;
        services.deadline = {&ui::behavior::DeadlineTable::request_from_sink, &deadlines};
        binding.attach(services);
    }
    [[nodiscard]] double deadline() const {
        return host->wake_pending() ? 0.0 : deadlines.next_deadline_s();
    }
    // Ticks while something is due now. Returns how often.
    int run_due() {
        int ticks = 0;
        while (deadline() <= clock.now_seconds() && ticks < 20) {
            host->begin_tick();
            binding.tick(clock.now_seconds());
            ++ticks;
        }
        return ticks;
    }
    void run(double seconds, double step = 0.05) {
        for (double at = 0.0; at < seconds - 1e-9; at += step) {
            provider->pump(clock.now_seconds());
            audio.advance(step);
            clock.advance(step);
            run_due();
        }
        provider->pump(clock.now_seconds());
        run_due();
    }

    [[nodiscard]] static ui::Node* find(ui::Node& node, std::string_view part) {
        if (node.part() == part) {
            return &node;
        }
        for (const auto& child : node.children()) {
            if (ui::Node* found = find(*child, part)) {
                return found;
            }
        }
        return nullptr;
    }
    [[nodiscard]] ui::Node& part(std::string_view name) {
        ui::Node* found = find(*element, name);
        expect(found != nullptr, name);
        return *found;
    }
    [[nodiscard]] static std::string aria(const ui::Node& node, std::string_view name) {
        for (const ui::AriaAttribute& pair : node.aria_attributes()) {
            if (pair.name == name) {
                return std::string(pair.value);
            }
        }
        return {};
    }
    void click(std::string_view name) {
        ui::Event event;
        event.type = ui::EventType::Click;
        (void)part(name).run_event_bindings(event);
    }
    bool key(std::uint32_t code) {
        ui::Event event;
        event.type = ui::EventType::KeyDown;
        event.key = code;
        (void)element->run_event_bindings(event);
        return event.prevent_default;
    }
    void pointer(std::string_view name, ui::EventType type, float x) {
        ui::Event event;
        event.type = type;
        event.button = ui::PointerButton::Left;
        event.x = x;
        (void)part(name).run_event_bindings(event);
    }
    void paint(DrawSink& sink, const rhi::Rect& box) {
        host->paint_node_content(part("surface"), box, 1.0F, sink);
    }
    [[nodiscard]] null::NullExternalTextureStats& textures() {
        return *null::null_external_texture_stats(*device);
    }
};

} // namespace media_view_test
