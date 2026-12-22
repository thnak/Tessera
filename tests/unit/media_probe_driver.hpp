// SPDX-License-Identifier: MIT
//
// Drives the generated `MediaProbe` fixture the way `HostBehaviorBinding` drives a component, with
// the fake provider, a manual clock and a manual audio device. Shared by the runtime test and the
// chrome golden.

#pragma once

#include "MediaProbe.hpp"
#include "media_view_test_support.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace media_view_test {

struct Probe {
    rt::ManualClock clock{100.0};
    hal::ManualAudioOutput audio;
    FakeMediaProvider* provider = nullptr;
    MediaService service{{.audio = &audio}};
    std::unique_ptr<rhi::Device> device =
        null::create_null_external_texture_device(rhi::DeviceDesc{});
    ui::Node root{9000};
    std::unique_ptr<MediaHost> host;
    ui::behavior::DeadlineTable deadlines;
    ui::behavior::Services services;
    ui::InputRouter router;
    demo::MediaProbe component;

    Probe() {
        auto fake = std::make_unique<FakeMediaProvider>();
        provider = fake.get();
        provider->add_source(movie("movie.mp4", 3.0));
        FakeSourceSpec song = movie("song.mp3", 60.0);
        song.width = 0;
        song.height = 0;
        provider->add_source(std::move(song));
        provider->add_source(movie("loop.mp4", 60.0));
        expect(service.add_provider("fake", std::move(fake)).has_value(), "the provider registers");
        MediaHostConfig config;
        config.device = [this] { return device.get(); };
        config.root = [this] { return &root; };
        host = std::make_unique<MediaHost>(service, clock, std::move(config));
        services.media = host.get();
        services.deadline = {&ui::behavior::DeadlineTable::request_from_sink, &deadlines};
        router.set_host_services(&services);
        component.build(root);
        component.mount();
        component.attach_behaviors(router);
        settle();
    }
    ~Probe() {
        component.detach_behaviors();
        component.unmount();
    }

    [[nodiscard]] double deadline() const {
        return host->wake_pending() ? 0.0 : deadlines.next_deadline_s();
    }
    // Ticks while something is due now, then lets the state reach the tree as a frame does.
    int settle() {
        int ticks = 0;
        component.flush_update();
        while (deadline() <= clock.now_seconds() && ticks < 20) {
            host->begin_tick();
            component.tick_behaviors(clock.now_seconds());
            component.flush_update();
            ++ticks;
        }
        return ticks;
    }
    void run(double seconds, double step = 0.05) {
        for (double at = 0.0; at < seconds - 1e-9; at += step) {
            provider->pump(clock.now_seconds());
            audio.advance(step);
            clock.advance(step);
            settle();
        }
    }

    [[nodiscard]] ui::Node& view() {
        return *root.children().front();
    }
    [[nodiscard]] static ui::Node* labelled(ui::Node& node, std::string_view label) {
        if (Scene::aria(node, "aria-label") == label ||
            (node.element_kind() == "Button" && node.paint_data() &&
             node.paint_data()->text == label)) {
            return &node;
        }
        for (const auto& child : node.children()) {
            if (ui::Node* found = labelled(*child, label)) {
                return found;
            }
        }
        return nullptr;
    }
    void press(ui::Node* node) {
        if (expect(node != nullptr, "the button exists")) {
            ui::Event event;
            event.type = ui::EventType::Click;
            (void)node->run_event_bindings(event);
            component.flush_update();
            component.tick_behaviors(clock.now_seconds()); // the frame the change caused
            settle();
        }
    }
    // The last two nodes of the component: the error code and the count of ended events.
    [[nodiscard]] std::string text(std::size_t from_end) {
        const auto& children = view().children();
        const ui::Node& node = *children[children.size() - 1 - from_end];
        return node.paint_data() ? node.paint_data()->text : std::string();
    }
};

} // namespace media_view_test
