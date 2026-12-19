// SPDX-License-Identifier: MIT
//
// Deterministic tracer event stream under ManualClock: the production AppHost frame path records
// style, layout, paint and frame zones with clock microseconds and nonzero durations, and a GPU
// timestamp interval is recorded on its own track. No wall clock, no GPU, no threads.

#include "tessera/app/host.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace {

using tessera::diagnostics::to_perfetto_trace_json;
using tessera::diagnostics::TraceCategory;
#if defined(TESSERA_ENABLE_TRACING)
using tessera::diagnostics::TraceEvent;
#endif
using tessera::diagnostics::TracePhase;
using tessera::diagnostics::TraceRecorder;
using tessera::diagnostics::TraceTrack;
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;

[[maybe_unused]] bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "tracer_frame: " << message << "\n";
    }
    return condition;
}

[[maybe_unused]] bool contains(std::string_view text, std::string_view needle) {
    return text.find(needle) != std::string_view::npos;
}

class AdvancingSink final : public tessera::ui::paint::PaintSink {
public:
    explicit AdvancingSink(tessera::runtime::ManualClock& clock)
        : clock_(&clock) {}

    void fill_rect(const Rect&, const Color&) override {
        advance();
    }
    void fill_rounded_rect(const Rect&, const Color&, float) override {
        advance();
    }
    void draw_text(const tessera::ui::paint::TextDraw&) override {
        advance();
    }

private:
    void advance() {
        if (clock_ != nullptr) {
            clock_->advance(0.004); // one 4 ms advance inside the paint stage
            clock_ = nullptr;
        }
    }
    tessera::runtime::ManualClock* clock_ = nullptr;
};

struct Seen {
    bool frame = false;
    bool style = false;
    bool layout = false;
    bool paint = false;
    bool paint_begin = false;
    bool paint_end = false;
    bool gpu_begin = false;
};

} // namespace

int main() {
#if defined(TESSERA_ENABLE_TRACING)
    Node root(1);
    auto card_ptr = std::make_unique<Node>(2);
    Node& card = root.add_child(std::move(card_ptr));
    card.set_element_kind("View");
    card.set_class_name("card");
    auto label_ptr = std::make_unique<Node>(3);
    Node& label = card.add_child(std::move(label_ptr));
    label.set_element_kind("Text");
    PaintData payload;
    payload.kind = PaintKind::Text;
    payload.text = "Trace";
    label.set_paint_data(std::move(payload));

    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    TraceRecorder trace(256, &clock, true);

    tessera::app::HostConfig config;
    config.width = 320.0f;
    config.height = 200.0f;
    config.trace = &trace;
    tessera::app::AppHost host(
        root,
        tessera::ui::style::compile_stylesheet(
            R"(.card { width: 200px; height: 100px; padding: 8px; background-color: #1e293b; }
Text { font-size: 16px; color: #e2e8f0; })"),
        loop, config);
    host.set_post_layout_hook(
        [](void* user) { static_cast<tessera::runtime::ManualClock*>(user)->advance(0.002); },
        &clock);

    (void)host.begin_frame(0.0);
    host.set_post_layout_hook(nullptr);
    AdvancingSink sink(clock);
    const auto painted = host.paint(sink);
    host.end_frame();
    if (!expect(painted.painted, "the frame painted")) {
        return 1;
    }

    const auto events = trace.events();
    Seen seen;
    std::uint64_t previous_ts = 0;
    std::uint64_t paint_begin_ts = 0;
    std::uint64_t paint_end_ts = 0;
    for (const TraceEvent& event : events) {
        if (event.ts < previous_ts) {
            tessera::testing::err() << "tracer_frame: timestamp went backwards\n";
            return 2;
        }
        previous_ts = event.ts;
        if (event.name == "frame") {
            seen.frame = true;
        } else if (event.name == "style" && event.category == TraceCategory::Style) {
            seen.style = true;
        } else if (event.name == "layout" && event.category == TraceCategory::Layout) {
            seen.layout = true;
        } else if (event.name == "paint" && event.category == TraceCategory::Paint) {
            seen.paint = true;
            if (event.phase == TracePhase::Begin) {
                seen.paint_begin = true;
                paint_begin_ts = event.ts;
            } else if (event.phase == TracePhase::End) {
                seen.paint_end = true;
                paint_end_ts = event.ts;
            }
        }
    }
    if (!expect(seen.frame && seen.style && seen.layout && seen.paint,
                "frame, style, layout and paint zones recorded") ||
        !expect(seen.paint_begin && seen.paint_end && paint_end_ts - paint_begin_ts == 4000,
                "paint brackets the 4 ms in-paint clock advance") ||
        !expect(!events.empty() && events.front().ts == 0, "timeline starts at clock zero")) {
        return 3;
    }

    clock.advance(0.016);
    trace.complete("gpu.frame", TraceCategory::Gpu, 2500, TraceTrack::Gpu, 1, 0);
    trace.stop();
    trace.instant("ignored", TraceCategory::Async);
    const auto after_gpu = trace.events();
    const TraceEvent& gpu = after_gpu.back();
    if (!expect(gpu.phase == TracePhase::Complete && gpu.track == TraceTrack::Gpu &&
                    gpu.duration == 2500 && gpu.ts + 2500 == trace.now_us(),
                "GPU interval backdated from the RHI duration") ||
        !expect(after_gpu.size() == events.size() + 1, "stopped tracer drops later events")) {
        return 4;
    }

    const std::string document = to_perfetto_trace_json(trace);
    if (!expect(contains(document, "\"traceEvents\":[") &&
                    contains(document, "\"name\":\"thread_name\"") &&
                    contains(document, "\"name\":\"CPU\"") &&
                    contains(document, "\"name\":\"GPU\""),
                "Perfetto document declares CPU and GPU tracks") ||
        !expect(
            contains(document, "\"cat\":\"style\"") && contains(document, "\"cat\":\"layout\"") &&
                contains(document, "\"cat\":\"paint\"") && contains(document, "\"cat\":\"frame\""),
            "CPU frame stages are present") ||
        !expect(contains(document, "\"ph\":\"X\"") && contains(document, "\"dur\":2500") &&
                    contains(document, "\"cat\":\"gpu\"") && contains(document, "\"tid\":2"),
                "GPU interval is a complete event on the GPU track")) {
        return 5;
    }
    tessera::testing::out() << "tracer_frame: ok\n";
    return 0;
#else
    tessera::testing::out() << "tracer_frame: ok (tracing compiled out)\n";
    return 0;
#endif
}
