// SPDX-License-Identifier: MIT
//
// AppHost production diagnostics (Phase 1, docs/design/perf-diagnostics-wiring.md): the host
// records one FrameDiagnosticsSample per completed frame at end_frame. Under a ManualClock that
// never advances every stage duration is a written 0; advancing the clock inside the frame (the
// post-layout hook, the paint sink) lands in the layout and paint brackets respectively. The
// allocation hook differences successive readings, and the layout text cache's hits/misses reach
// the process-wide perf registry. Deterministic: ManualClock stepping only, no wall times.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Dirty;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::paint::TextDraw;
using tessera::ui::style::compile_stylesheet;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_host_diagnostics: " << message << "\n";
    }
    return condition;
}

class RecordingSink : public tessera::ui::paint::PaintSink {
public:
    struct Fill {
        Rect rect;
        Color color;
    };

    void fill_rect(const Rect& rect, const Color& color) override {
        fills.push_back({rect, color});
    }
    void fill_rounded_rect(const Rect& rect, const Color& color, float) override {
        fills.push_back({rect, color});
    }
    void draw_text(const TextDraw& run) override {
        texts.emplace_back(run.text);
    }

    std::vector<Fill> fills;
    std::vector<std::string> texts;
};

PaintData text_payload(std::string text) {
    PaintData data;
    data.kind = PaintKind::Text;
    data.text = std::move(text);
    return data;
}

// A fixed-advance measurer, so the diagnostics block's layout is deterministic and its measure
// calls are countable (the layout engine's TextMeasureCache answers repeat asks).
class CountingMeasurer final : public tessera::ui::text::TextMeasurer {
public:
    tessera::ui::text::TextMetrics
    measure(std::string_view text, const tessera::ui::text::TextStyle&,
            const tessera::ui::text::TextConstraints&) const override {
        ++calls;
        return {static_cast<float>(text.size()) * 8.0f, 16.0f, 12.0f, 1};
    }

    mutable std::size_t calls = 0;
};

// The allocation-hook fixture: a cumulative count the host differences per recorded frame.
std::size_t fake_allocations(void* user) noexcept {
    return *static_cast<std::size_t*>(user);
}

} // namespace

int main() {
    tessera::app::HostConfig config;
    config.width = 320.0f;
    config.height = 200.0f;
    // --- 10. Production diagnostics: a recorded frame per end_frame, deterministic zeros ------
    // Phase 1 wiring: the host records one FrameDiagnosticsSample per completed frame. Under a
    // ManualClock that never advances every stage duration is a written 0, the first frame's
    // damage and scissors are carried, the allocation hook differences per frame, and the layout
    // text cache's hits/misses reach the process-wide perf registry.
    {
        Node diag_root(1);
        auto diag_card_ptr = std::make_unique<Node>(2);
        Node& diag_card = diag_root.add_child(std::move(diag_card_ptr));
        diag_card.set_element_kind("View");
        diag_card.set_class_name("card");
        auto diag_label_ptr = std::make_unique<Node>(3);
        Node& diag_label = diag_card.add_child(std::move(diag_label_ptr));
        diag_label.set_element_kind("Text");
        diag_label.set_paint_data(text_payload("Diagnostics"));

        auto measurer = std::make_shared<CountingMeasurer>();
        tessera::runtime::ManualClock diag_clock;
        tessera::runtime::RuntimeLoop diag_loop(diag_clock);
        tessera::app::HostConfig diag_config = config;
        diag_config.text_measurer = measurer;
        tessera::app::AppHost diag_host(diag_root, compile_stylesheet(R"(
.card { width: 200px; height: 100px; padding: 8px; background-color: #1e293b; }
Text { font-size: 16px; color: #e2e8f0; }
)"),
                                        diag_loop, diag_config);

        std::size_t fake_count = 0;
        diag_host.set_allocation_counter(&fake_allocations, &fake_count);
        const auto perf_before = tessera::ui::perf::snapshot();
        (void)diag_host.begin_frame(0.0);
        RecordingSink diag_sink;
        const auto diag_paint = diag_host.paint(diag_sink);
        diag_host.end_frame();
        const auto& diag = diag_host.frame_diagnostics();
        if (!expect(diag.frames() == 1, "one frame recorded at end_frame") ||
            !expect(diag.last().redraw_scissors >= 1, "the recorded frame carries its damage") ||
            !expect(diag.last().style_ms == 0.0 && diag.last().layout_ms == 0.0 &&
                        diag.last().paint_ms == 0.0 && diag.last().frame_ms == 0.0,
                    "a stalled ManualClock writes zero stage durations") ||
            !expect(diag.total_style_ms() == 0.0 && diag.total_frame_ms() == 0.0,
                    "the cumulative stage totals are zero too") ||
            !expect(diag.last().allocations == 0,
                    "no allocation happened between hook and frame") ||
            !expect(diag.last().allocation_bytes == 0 && diag.last().arena_high_water_bytes == 0,
                    "bytes and arena high-water stay honestly zero (no producer)") ||
            !expect(diag_paint.painted, "the diagnostics frame painted") ||
            !expect(measurer->calls >= 1, "layout measured the text through the cache")) {
            return 40;
        }
        const auto perf_after_first = tessera::ui::perf::snapshot();
        const auto first_delta = tessera::ui::perf::delta(perf_before, perf_after_first);
        if (!expect(first_delta[static_cast<std::size_t>(
                        tessera::ui::perf::Counter::TextMeasureMiss)] >= 1,
                    "the first layout's text measures are misses in the registry") ||
            !expect(
                first_delta[static_cast<std::size_t>(tessera::ui::perf::Counter::SinkShapeHit)] ==
                        0 &&
                    first_delta[static_cast<std::size_t>(
                        tessera::ui::perf::Counter::SinkShapeMiss)] == 0,
                "the recording sink has no shape cache to count")) {
            return 41;
        }

        // The bracket is constructed at begin_frame entry, so an advance before the call is
        // invisible to it (correctly); and begin_frame is synchronous, so an advance after the
        // call is invisible too. The post-layout hook runs inside the frame (after the layout
        // pass, before finish_frame), which is the layout half, and the paint half is advanced
        // from inside the paint by the sink. Both must read their advances and compose.
        diag_label.set_paint_data(text_payload("Diagnostics 2"));
        diag_label.mark_dirty(Dirty::Layout);
        fake_count += 7;
        diag_host.set_post_layout_hook(
            [](void* user) { static_cast<tessera::runtime::ManualClock*>(user)->advance(0.01); },
            &diag_clock);
        (void)diag_host.begin_frame(1.0 / 60.0);
        diag_host.set_post_layout_hook(nullptr);
        struct AdvancingSink final : RecordingSink {
            tessera::runtime::ManualClock* clock = nullptr;
            void fill_rect(const Rect& rect, const Color& color) override {
                if (clock != nullptr) {
                    clock->advance(0.004);
                    clock = nullptr;
                }
                RecordingSink::fill_rect(rect, color);
            }
        } diag_sink_two;
        diag_sink_two.clock = &diag_clock;
        (void)diag_host.paint(diag_sink_two);
        diag_host.end_frame();
        if (!expect(diag.frames() == 2, "the second frame is recorded") ||
            !expect(diag.last().allocations == 7,
                    "the allocation hook differences successive readings") ||
            !expect(diag.last().layout_ms >= 10.0,
                    "the layout bracket reads the in-frame advance") ||
            !expect(diag.last().paint_ms >= 4.0, "the paint bracket reads its advance") ||
            !expect(diag.last().frame_ms ==
                        diag.last().style_ms + diag.last().layout_ms + diag.last().paint_ms,
                    "the stage durations compose into the frame total") ||
            !expect(diag.last().record_ms == 0.0 && diag.last().submit_ms == 0.0,
                    "a headless frame leaves the window-driver stages at zero")) {
            return 42;
        }
        // Render stages from the window driver (issue #1855): observe_render_stages() stamps the
        // pair for the frame end_frame records, composes into frame_ms, reaches the cumulative
        // counters, and a bad value is stored as 0. The next begin_frame resets the pair.
        (void)diag_host.begin_frame(1.0 / 60.0);
        diag_host.observe_render_stages(1.5, 2.25);
        diag_host.end_frame();
        if (!expect(diag.frames() == 3 && diag.last().record_ms == 1.5 &&
                        diag.last().submit_ms == 2.25,
                    "the window-driver record and submit stages are recorded") ||
            !expect(diag.last().frame_ms == diag.last().style_ms + diag.last().layout_ms +
                                                diag.last().paint_ms + 1.5 + 2.25,
                    "frame_ms includes the record and submit stages") ||
            !expect(diag.total_record_ms() == 1.5 && diag.total_submit_ms() == 2.25,
                    "record and submit accumulate in the totals")) {
            return 45;
        }
        (void)diag_host.begin_frame(1.0 / 60.0);
        diag_host.observe_render_stages(-1.0, std::numeric_limits<double>::quiet_NaN());
        diag_host.end_frame();
        if (!expect(diag.last().record_ms == 0.0 && diag.last().submit_ms == 0.0,
                    "invalid record/submit timings are stored as zero") ||
            !expect(diag.total_record_ms() == 1.5 && diag.total_submit_ms() == 2.25,
                    "invalid timings do not move the totals")) {
            return 46;
        }
        const auto second_delta =
            tessera::ui::perf::delta(perf_after_first, tessera::ui::perf::snapshot());
        if (!expect(second_delta[static_cast<std::size_t>(
                        tessera::ui::perf::Counter::TextMeasureHit)] >= 1,
                    "a repeat measure is served from the layout cache")) {
            return 43;
        }
        // Clearing the hook returns the field to its production default of 0.
        diag_host.set_allocation_counter(nullptr);
        (void)diag_host.begin_frame(1.0 / 60.0);
        diag_host.end_frame();
        if (!expect(diag.last().allocations == 0, "a cleared hook reports zero allocations")) {
            return 44;
        }
    }

    tessera::testing::out() << "app_host_diagnostics: ok\n";
    return 0;
}
