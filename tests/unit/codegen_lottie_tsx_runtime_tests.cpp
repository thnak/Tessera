// SPDX-License-Identifier: MIT
//
// `<Lottie>` from TSX, end to end (#1323): the generated base is attached the way
// `HostBehaviorBinding` attaches it, with a content host over a null device and a manual clock.
// What it proves beside playback is what wakes: a paused, finished, off-screen or reduced-motion
// animation arms no deadline and dirties nothing.

#include "LottieProbe.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/behavior/content_host.hpp"
#include "tessera/ui/behavior/deadline_table.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;
namespace rhi = tessera::rendering::rhi;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "codegen_lottie: " << message << "\n";
        ++failures;
    }
    return condition;
}

struct DrawSink final : ui::paint::PaintSink {
    std::vector<ui::paint::TextureDraw> draws;
    void fill_rect(const rhi::Rect&, const rhi::Color&) override {}
    void fill_rounded_rect(const rhi::Rect&, const rhi::Color&, float) override {}
    void draw_texture(const ui::paint::TextureDraw& draw) override {
        draws.push_back(draw);
    }
};

struct Probe {
    double now = 100.0;
    bool reduced = false;
    float scrolled = 0.0F; // how far the component is moved out of the window
    std::string document;
    tessera::runtime::ManualIoExecutor worker{16};
    std::unique_ptr<rhi::Device> device =
        tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    std::vector<const ui::paint::NodePaintHook*> hooks;
    ui::Node root{9000};
    ui::behavior::ContentHost content;
    ui::behavior::DeadlineTable deadlines;
    ui::behavior::Services services;
    ui::InputRouter router;
    demo::LottieProbe component;

    Probe() {
        std::ifstream in(TESSERA_LOTTIE_DIR "/square.lottie.json", std::ios::binary);
        document.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        content.context = this;
        content.add_paint_hook = [](void* self, ui::paint::NodePaintHook& hook) {
            static_cast<Probe*>(self)->hooks.push_back(&hook);
            return true;
        };
        content.remove_paint_hook = [](void* self, ui::paint::NodePaintHook& hook) {
            std::erase(static_cast<Probe*>(self)->hooks, &hook);
        };
        content.device = [](void* self) { return static_cast<Probe*>(self)->device.get(); };
        content.asset = [](void* self, std::string_view name) {
            const std::string& text = static_cast<Probe*>(self)->document;
            return name == "square.lottie.json" ? std::as_bytes(std::span(text.data(), text.size()))
                                                : std::span<const std::byte>{};
        };
        content.reduced_motion = [](void* self) { return static_cast<Probe*>(self)->reduced; };
        content.executor = [](void* self) -> tessera::runtime::IoTaskExecutor* {
            return &static_cast<Probe*>(self)->worker;
        };
        content.root = [](void* self) -> const ui::Node* {
            return &static_cast<Probe*>(self)->root;
        };
        services.content = &content;
        services.now_s = now;
        services.deadline = {&ui::behavior::DeadlineTable::request_from_sink, &deadlines};
        router.set_host_services(&services);
        root.set_bounds({0, 0, 400, 400});
        component.build(root);
        component.mount();
        component.attach_behaviors(router);
    }
    ~Probe() {
        component.detach_behaviors();
        component.unmount();
    }

    static ui::Node* labelled(ui::Node& node, std::string_view label) {
        for (const ui::AriaAttribute& pair : node.aria_attributes()) {
            if (pair.name == "aria-label" && pair.value == label) {
                return &node;
            }
        }
        for (const auto& child : node.children()) {
            if (ui::Node* found = labelled(*child, label)) {
                return found;
            }
        }
        return nullptr;
    }
    // There is no layout here: give every node a box, as a frame would.
    static void box(ui::Node& node, float at) {
        node.set_bounds({at, at, 64, 64});
        for (const auto& child : node.children()) {
            box(*child, 0.0F);
        }
    }
    void layout() {
        for (const auto& child : root.children()) {
            box(*child, scrolled);
        }
    }
    void tick() {
        component.flush_update();
        layout();
        component.tick_behaviors(now);
        // The worker's turn: what the tick queued is done before the next one.
        (void)worker.run(16);
        (void)worker.run_completions(16);
        component.flush_update();
    }
    void run(double seconds) {
        for (double at = 0.0; at < seconds - 1e-9; at += 1.0 / 60.0) {
            now += 1.0 / 60.0;
            tick();
        }
    }
    // The button whose text is `label`.
    static ui::Node* button(ui::Node& node, std::string_view label) {
        if (node.paint_data() && node.paint_data()->text == label) {
            return &node;
        }
        for (const auto& child : node.children()) {
            if (ui::Node* found = button(*child, label)) {
                return found;
            }
        }
        return nullptr;
    }
    void press(std::string_view label) {
        ui::Node* target = button(root, label);
        if (!expect(target != nullptr, "the button exists")) {
            return;
        }
        ui::Event event;
        event.type = ui::EventType::Click;
        (void)target->run_event_bindings(event);
        tick();
    }
    void clean() {
        root.clear_subtree_dirty(ui::Dirty::All);
        root.clear_dirty(ui::Dirty::All);
    }
    // Draws the node the label names through every registered hook.
    std::size_t draws(std::string_view label) {
        DrawSink sink;
        if (ui::Node* node = labelled(root, label)) {
            for (const ui::paint::NodePaintHook* hook : hooks) {
                hook->paint_node_content(*node, {0, 0, 64, 64}, 1.0F, sink);
            }
        }
        return sink.draws.size();
    }
    // The component's last two nodes: the counts of `onComplete` and `onError`.
    std::string text(std::size_t from_end) {
        const auto& children = root.children().front()->children();
        const ui::Node& node = *children[children.size() - 1 - from_end];
        return node.paint_data() ? node.paint_data()->text : std::string();
    }
};

bool labelled_role_is_image(Probe& p) {
    const ui::Node* node = Probe::labelled(p.root, "Once");
    return node != nullptr && node->role_kind() == ui::AriaRole::Image;
}

void paused_then_played_once() {
    Probe p;
    p.tick();
    p.tick();
    // The conditional one is built before it is shown, as every branch is.
    expect(p.hooks.size() == 3, "each Lottie lends a paint hook");
    expect(p.text(0) == "1", "a missing document reaches onError once");
    expect(labelled_role_is_image(p), "a labelled Lottie is an image");
    (void)p.draws("Once"); // paint says how large the raster is
    p.tick();
    p.tick();
    expect(p.draws("Once") == 1, "the held frame is painted");
    expect(!std::isfinite(p.deadlines.next_deadline_s()), "paused: nothing wakes");
    p.clean();
    p.run(1.0);
    expect(p.root.subtree_dirty() == ui::Dirty::Clean, "paused: nothing is dirtied");

    p.press("Play");
    expect(std::isfinite(p.deadlines.next_deadline_s()), "playing asks for the next frame");
    p.clean();
    p.run(0.5);
    expect(p.root.subtree_dirty() != ui::Dirty::Clean, "playing dirties the node");
    expect(p.text(1) == "0", "not complete halfway");
    p.run(1.0);
    expect(p.text(1) == "1", "onComplete once");
    expect(!std::isfinite(p.deadlines.next_deadline_s()), "finished: nothing wakes");
    p.clean();
    p.run(1.0);
    expect(p.root.subtree_dirty() == ui::Dirty::Clean && p.text(1) == "1",
           "finished: nothing is dirtied and nothing is reported again");
}

void off_screen_hidden_and_reduced_motion() {
    Probe p;
    p.press("Extra");
    p.run(0.2);
    ui::Node* forever = Probe::labelled(p.root, "Forever");
    if (!expect(forever != nullptr && p.hooks.size() == 3, "the conditional Lottie mounts")) {
        return;
    }
    expect(std::isfinite(p.deadlines.next_deadline_s()), "a looping autoplay keeps ticking");

    // Scrolled out of the window.
    p.scrolled = 1000.0F;
    p.tick();
    p.clean();
    p.run(0.5);
    expect(p.root.subtree_dirty() == ui::Dirty::Clean &&
               !std::isfinite(p.deadlines.next_deadline_s()),
           "off screen: no wake and nothing dirtied");
    p.scrolled = 0.0F;
    p.tick();
    expect(std::isfinite(p.deadlines.next_deadline_s()), "back on screen it goes on");

    p.reduced = true;
    p.tick();
    p.clean();
    p.run(0.5);
    expect(p.root.subtree_dirty() == ui::Dirty::Clean &&
               !std::isfinite(p.deadlines.next_deadline_s()),
           "reduced motion: one still frame");

    p.reduced = false;
    p.press("Extra");
    p.tick();
    expect(Probe::labelled(p.root, "Forever") == nullptr &&
               !std::isfinite(p.deadlines.next_deadline_s()),
           "unmounted: nothing wakes");
}

} // namespace

int main() {
    paused_then_played_once();
    off_screen_hidden_and_reduced_motion();
    return failures == 0 ? 0 : 1;
}
