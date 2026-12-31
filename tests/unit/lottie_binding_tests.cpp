// SPDX-License-Identifier: MIT
//
// `<Lottie>` off the UI thread (#1323, ADR-154): with a manual executor nothing is decoded or
// rasterized until the test runs the worker, one task is in flight per element, a paused,
// finished, off-screen or detached one posts nothing and arms no wake, and a task whose element is
// gone does nothing.

#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/path/lottie_animation.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/behavior/content_host.hpp"
#include "tessera/ui/behavior/deadline_table.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/lottie/lottie_binding.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/texture_draw.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;
namespace rhi = tessera::rendering::rhi;
using tessera::rendering::path::LottieError;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "lottie_binding: " << message << "\n";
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

struct Harness {
    double now = 10.0;
    float side = 64.0F;
    std::string document;
    tessera::runtime::ManualIoExecutor worker{8};
    bool lend_worker = true;
    int frames_requested = 0;
    int completed = 0;
    int errors = 0;
    std::unique_ptr<rhi::Device> device =
        tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    ui::Node root{1};
    ui::Node* box = nullptr;
    ui::behavior::ContentHost content;
    ui::behavior::DeadlineTable deadlines;
    ui::behavior::Services services;
    ui::lottie::LottieBinding lottie;

    Harness() {
        std::ifstream in(TESSERA_LOTTIE_DIR "/square.lottie.json", std::ios::binary);
        document.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        content.context = this;
        content.add_paint_hook = [](void*, ui::paint::NodePaintHook&) { return true; };
        content.remove_paint_hook = [](void*, ui::paint::NodePaintHook&) {};
        content.device = [](void* self) { return static_cast<Harness*>(self)->device.get(); };
        content.asset = [](void* self, std::string_view) {
            const std::string& text = static_cast<Harness*>(self)->document;
            return std::as_bytes(std::span(text.data(), text.size()));
        };
        content.executor = [](void* self) -> tessera::runtime::IoTaskExecutor* {
            auto& harness = *static_cast<Harness*>(self);
            return harness.lend_worker ? &harness.worker : nullptr;
        };
        content.content_ready = [](void* self) { ++static_cast<Harness*>(self)->frames_requested; };
        services.content = &content;
        services.now_s = now;
        services.deadline = {&ui::behavior::DeadlineTable::request_from_sink, &deadlines};
        root.set_bounds({0, 0, 400, 400});
        auto node = std::make_unique<ui::Node>(2);
        node->set_bounds({0, 0, side, side});
        box = &root.add_child(std::move(node));
        lottie.set_src("square.lottie.json");
        lottie.on(
            ui::lottie::LottieEventKind::Complete,
            [](void* self) { ++static_cast<Harness*>(self)->completed; }, this);
        lottie.on(
            ui::lottie::LottieEventKind::Error,
            [](void* self) { ++static_cast<Harness*>(self)->errors; }, this);
        lottie.build(*box);
    }
    ~Harness() {
        lottie.detach();
    }

    void attach() {
        lottie.attach(services);
    }
    void tick() {
        lottie.tick(now);
    }
    // One task body and its completion.
    void work() {
        (void)worker.run(8);
        (void)worker.run_completions(8);
    }
    std::size_t paint() {
        DrawSink sink;
        lottie.paint_hook().paint_node_content(*box, {0, 0, side, side}, 1.0F, sink);
        return sink.draws.size();
    }
    // What a window does in a frame: tick, let the worker finish, paint.
    void frames(int count) {
        for (int i = 0; i < count; ++i) {
            now += 1.0 / 60.0;
            tick();
            work();
            (void)paint();
        }
    }
    [[nodiscard]] bool idle() const {
        return !std::isfinite(deadlines.next_deadline_s());
    }
    void clean() {
        root.clear_subtree_dirty(ui::Dirty::All);
        root.clear_dirty(ui::Dirty::All);
    }
};

void nothing_runs_on_the_ui_thread() {
    Harness h;
    h.attach();
    h.tick();
    expect(h.worker.pending_work() == 1, "the document is queued for the worker");
    expect(!h.lottie.frame() && h.paint() == 0, "nothing is decoded or drawn before it runs");
    h.tick();
    expect(h.worker.pending_work() == 1, "one task at a time");
    h.work();
    expect(h.lottie.frame().has_value() && h.frames_requested == 1,
           "the completion applies the document and asks for a frame");
    expect(h.paint() == 0, "paint only learns the size");
    h.tick();
    expect(h.worker.pending_work() == 1 && h.paint() == 0, "the raster is queued");
    h.work();
    expect(h.paint() == 1, "the finished frame is drawn");

    h.clean();
    h.frames(60);
    expect(h.worker.stats().posted == 2, "paused: no more tasks");
    expect(h.idle() && h.root.subtree_dirty() == ui::Dirty::Clean,
           "paused: no wake and nothing dirtied");

    // A lost device: the kept pixels upload again, nothing is rasterized.
    const_cast<ui::paint::NodePaintHook&>(h.lottie.paint_hook()).on_device_lost();
    expect(h.paint() == 1, "uploaded again");
    h.tick();
    expect(h.worker.stats().posted == 2, "without the worker");
}

void a_slow_worker_drops_frames() {
    Harness h;
    h.lottie.set_default_playing(true);
    h.attach();
    h.frames(3);
    for (int i = 0; i < 20; ++i) { // the worker is stuck while the clock runs
        h.now += 1.0 / 60.0;
        h.tick();
    }
    expect(h.worker.pending_work() == 1, "frames do not queue up behind a slow one");
    h.work();
    const auto posted = h.worker.stats().posted;
    h.tick();
    expect(h.worker.stats().posted == posted + 1, "the latest frame is asked for next");
    h.frames(120);
    expect(h.completed == 1 && h.idle(), "it finishes once and then nothing wakes");
    const auto done = h.worker.stats().posted;
    h.frames(30);
    expect(h.worker.stats().posted == done, "finished: no more tasks");
}

void off_screen_and_detach() {
    Harness h;
    h.lottie.set_default_playing(true);
    h.lottie.set_loop(true);
    h.attach();
    h.frames(5);
    h.box->set_bounds({1000, 1000, 64, 64});
    h.frames(2);
    const auto posted = h.worker.stats().posted;
    h.frames(30);
    expect(h.worker.stats().posted == posted && h.idle(), "off screen: no tasks and no wake");
    h.box->set_bounds({0, 0, 64, 64});
    h.now += 1.0 / 60.0;
    h.tick();
    expect(!h.idle(), "back on screen it goes on");
    h.lottie.set_src("other.lottie.json");
    h.tick();
    const auto frames = h.frames_requested;
    h.lottie.detach();
    h.work();
    expect(h.frames_requested == frames && !h.lottie.frame() && h.idle(),
           "a task whose element is gone reaches nobody");
}

void detached_with_work_queued() {
    Harness h;
    h.attach();
    h.tick();
    h.lottie.detach();
    expect(h.worker.pending_work() == 1, "the queued load stays in the queue");
    h.work();
    expect(h.worker.stats().failed == 0 && !h.lottie.frame() && h.frames_requested == 0,
           "and does nothing");
}

void refusals_and_errors() {
    Harness refused;
    refused.lend_worker = false;
    refused.attach();
    refused.tick();
    refused.tick();
    expect(refused.lottie.error() == LottieError::unsupported && refused.errors == 1,
           "without a worker it reports unsupported");

    Harness broken;
    broken.document = "{\"v\":\"5\"}";
    broken.attach();
    broken.tick();
    expect(!broken.lottie.error(), "a bad document is found by the worker");
    broken.work();
    broken.tick();
    broken.tick();
    expect(broken.lottie.error() == LottieError::malformed && broken.errors == 1 && broken.idle(),
           "onError once");

    Harness full;
    tessera::runtime::ManualIoExecutor& worker = full.worker;
    for (int i = 0; i < 8; ++i) {
        (void)worker.post({[] {}, {}});
    }
    full.attach();
    full.tick();
    expect(!full.idle(), "a refused post is retried");
    (void)worker.run(8);
    full.now += 0.05;
    full.tick();
    full.work();
    expect(full.lottie.frame().has_value(), "and then decodes");
}

} // namespace

int main() {
    nothing_runs_on_the_ui_thread();
    a_slow_worker_drops_frames();
    off_screen_and_detach();
    detached_with_work_queued();
    refusals_and_errors();
    return failures == 0 ? 0 : 1;
}
