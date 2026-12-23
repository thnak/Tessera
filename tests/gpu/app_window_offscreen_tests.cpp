// SPDX-License-Identifier: MIT
//
// The window driver's half of the offscreen layer pool (docs/design/gpu/offscreen-layers.md section
// 5e), on a real window and swapchain: six masked boxes present with both pooled targets recycled
// and nothing refused, and the same scene under a pool capped at one target paints its masks
// without the effect - which must show as a counter, as the run's stats, and as ONE logged warning,
// not as a silent difference. Skips when the platform has no window backend or presentation
// surface.

#include "tessera/app/window.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

namespace diag = tessera::diagnostics;
using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;

constexpr int kBoxes = 6;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_offscreen: " << message << "\n";
    }
    return condition;
}

// The value of the metric registered under `wanted`, or the sentinel when absent. The window
// driver now registers its activity gauges into the same borrowed registry before the offscreen
// pool registers its refusal counter, so the slot index is no longer a contract - the name is.
[[nodiscard]] std::uint64_t metric_value(const diag::MetricsRegistry& metrics,
                                         std::string_view wanted) noexcept {
    for (const diag::MetricSample& sample : metrics.snapshot()) {
        if (sample.name == wanted) {
            return sample.value;
        }
    }
    return diag::MetricsRegistry::kInvalidMetric;
}

// The pool's own warnings. A loaded machine can also log a UI-thread stall (`app` category) from
// the group's watchdog into the same logger, which says nothing about the pool.
[[nodiscard]] std::vector<diag::LogRecord> gpu_records(const diag::MemoryLogSink& sink) {
    std::vector<diag::LogRecord> records;
    for (const diag::LogRecord& record : sink.records()) {
        if (record.category == diag::LogCategory::Gpu) {
            records.push_back(record);
        }
    }
    return records;
}

struct Outcome {
    bool available = false;
    tessera::app::WindowFrameStats stats;
};

Outcome run(std::uint32_t max_targets, diag::Logger& logger, diag::MetricsRegistry& metrics) {
    Node root(1);
    for (int index = 0; index < kBoxes; ++index) {
        Node& box = root.add_child(std::make_unique<Node>(static_cast<std::uint64_t>(index + 2)));
        box.set_element_kind("Box");
    }
    tessera::app::WindowOptions options;
    options.title = "Tessera app-window offscreen";
    options.width = 320;
    options.height = 400;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    options.runtime.glass_max_blur_targets = max_targets;
    options.logger = &logger;
    options.metrics = &metrics;

    tessera::app::WindowHost host(
        root,
        compile_stylesheet("Box { width: 200px; height: 40px; background-color: #ff0000; "
                           "mask-image: linear-gradient(90deg, #000000, rgba(0, 0, 0, 0)); }"),
        options);
    Outcome outcome;
    outcome.available = host.available();
    if (outcome.available) {
        outcome.stats = host.run(4);
    }
    return outcome;
}

// The window's idle branch: once nothing has used an offscreen layer for `offscreen_idle_seconds`
// and the frames in flight are done, the pool's targets are destroyed (a static UI holds no layer
// memory), and the next change that needs a mask builds them again without refusing anything. The
// threshold is shortened so the test does not wait the production two seconds; `pump_once` is the
// bounded single-iteration seam that shares the settled-scene branch with `run()`.
bool idle_trim() {
    Node root(1);
    std::vector<Node*> boxes;
    for (int index = 0; index < kBoxes; ++index) {
        Node& box = root.add_child(std::make_unique<Node>(static_cast<std::uint64_t>(index + 2)));
        box.set_element_kind("Box");
        boxes.push_back(&box);
    }
    diag::Logger logger;
    diag::MetricsRegistry metrics;
    tessera::app::WindowOptions options;
    options.title = "Tessera app-window offscreen idle";
    options.width = 320;
    options.height = 400;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    options.logger = &logger;
    options.metrics = &metrics;
    options.runtime.offscreen_idle_seconds = 0.15;
    tessera::app::WindowHost host(
        root,
        compile_stylesheet("Box { width: 200px; height: 40px; background-color: #ff0000; "
                           "mask-image: linear-gradient(90deg, #000000, rgba(0, 0, 0, 0)); }"),
        options);
    if (!host.available()) {
        return true; // the caller already skipped on the first window
    }

    const auto pump_until = [&](auto done, std::chrono::seconds limit) {
        const auto deadline = std::chrono::steady_clock::now() + limit;
        while (!done() && std::chrono::steady_clock::now() < deadline) {
            (void)host.pump_once();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return done();
    };

    if (!expect(pump_until([&] { return host.stats().presented >= 1; }, std::chrono::seconds(10)),
                "the masked scene presents under pump_once") ||
        !expect(host.stats().offscreen_bytes > 0,
                "the pool holds its targets while they are used")) {
        return false;
    }
    if (!expect(
            pump_until([&] { return host.stats().offscreen_bytes == 0; }, std::chrono::seconds(10)),
            "an idle window destroys the pool's targets")) {
        return false;
    }

    // A change that needs the masks again rebuilds the pool; nothing is refused or logged.
    const std::uint32_t before = host.stats().presented;
    for (Node* box : boxes) {
        box->set_inline_style_text("height", "41px");
    }
    return expect(pump_until([&] { return host.stats().presented > before; },
                             std::chrono::seconds(10)),
                  "a restyle after the trim presents again") &&
           expect(host.stats().offscreen_bytes > 0 && host.stats().offscreen_refused == 0,
                  "the pool is rebuilt on demand and refused nothing");
}

} // namespace

int main() {
    {
        diag::Logger logger;
        diag::MemoryLogSink sink;
        logger.add_sink(sink);
        diag::MetricsRegistry metrics;
        const Outcome roomy = run(4, logger, metrics);
        if (!roomy.available) {
            tessera::testing::out()
                << "app_window_offscreen: skipped (no window backend or presentation "
                   "surface)\n";
            return 0;
        }
        if (!expect(roomy.stats.presented >= 3, "the masked scene presents") ||
            !expect(roomy.stats.offscreen_peak_live == 2,
                    "six masked boxes need two live targets, not twelve") ||
            !expect(roomy.stats.offscreen_refused == 0 && gpu_records(sink).empty(),
                    "nothing was refused, nothing was logged") ||
            !expect(metric_value(metrics, "gpu.offscreen.refused") == 0,
                    "the refusal counter exists and reads zero")) {
            return 1;
        }
    }
    {
        diag::Logger logger;
        diag::MemoryLogSink sink;
        logger.add_sink(sink);
        diag::MetricsRegistry metrics;
        const Outcome starved = run(1, logger, metrics);
        if (!expect(starved.available && starved.stats.presented >= 3,
                    "the starved scene still presents") ||
            !expect(starved.stats.offscreen_refused >= static_cast<std::uint64_t>(kBoxes),
                    "every mask the one-target pool could not take is counted") ||
            !expect(metric_value(metrics, "gpu.offscreen.refused") ==
                        starved.stats.offscreen_refused,
                    "and so is the metric") ||
            !expect(gpu_records(sink).size() == 1, "exactly one warning for the whole run") ||
            !expect(gpu_records(sink).front().message.find("TESSERA_GPU_OFFSCREEN_EXHAUSTED") == 0,
                    "carrying the code, in the gpu category")) {
            tessera::testing::err() << "app_window_offscreen: frames=" << starved.stats.frames
                                    << " presented=" << starved.stats.presented
                                    << " refused=" << starved.stats.offscreen_refused << "\n";
            return 2;
        }
    }
    if (!idle_trim()) {
        return 3;
    }
    tessera::testing::out() << "app_window_offscreen: ok\n";
    return 0;
}
