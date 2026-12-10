// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/app/bench_report.hpp"
#include "tessera/app/frame_times.hpp"

#include <cmath>
#include <string>

namespace {

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "bench_report: " << message << "\n";
    }
    return condition;
}

bool near(double a, double b) {
    return std::fabs(a - b) < 1e-6;
}

} // namespace

int main() {
    using tessera::app::PresentRecorder;

    // 13 presents 10 ms apart, then one 50 ms hitch: 13 intervals; warmup 2 drops the first two.
    PresentRecorder recorder;
    double t = 100.0;
    recorder.on_present(t);
    for (int i = 0; i < 12; ++i) {
        t += 0.010;
        recorder.on_present(t);
    }
    t += 0.050;
    recorder.on_present(t);
    const auto summary = recorder.summarize(2);
    if (!expect(summary.intervals == 11, "warmup drops the leading intervals") ||
        !expect(near(summary.first_present_seconds, 100.0), "first present stamp") ||
        !expect(near(summary.p50_ms, 10.0), "median is the steady interval") ||
        !expect(near(summary.max_ms, 50.0), "max is the hitch") ||
        !expect(summary.p99_ms > summary.p95_ms && summary.p95_ms >= summary.p50_ms,
                "percentiles are ordered")) {
        return 1;
    }

    // Nothing presented: a zeroed summary, no crash.
    PresentRecorder empty;
    if (!expect(empty.summarize(10).intervals == 0, "empty recorder")) {
        return 1;
    }

    // Reset starts a new run.
    recorder.reset();
    if (!expect(recorder.summarize(0).intervals == 0, "reset clears intervals")) {
        return 1;
    }

    // Capacity is a hard bound: further presents never grow the series.
    for (std::size_t i = 0; i < PresentRecorder::kCapacity + 100; ++i) {
        recorder.on_present(1.0 + static_cast<double>(i) * 0.001);
    }
    if (!expect(recorder.summarize(0).intervals == PresentRecorder::kCapacity, "bounded series")) {
        return 1;
    }

    // The JSON line carries the Qt schema keys and no embedded newline.
    tessera::app::WindowFrameStats stats;
    stats.frames = 5;
    stats.presented = 4;
    stats.frame_times = summary;
    const std::string json = tessera::app::format_bench_json("unit", stats, 2, -1.0);
    for (const char* key :
         {"\"app\":\"unit\"", "\"first_frame_ms_since_main\":null",
          "\"first_frame_ms_since_process_start\":", "\"frames\":11", "\"warmup\":2",
          "\"presented\":4", "\"frame_ms\":{\"mean\":", "\"p50\":10.000",
          "\"p95\":", "\"p99\":", "\"process_memory\":", "\"gpu_memory\":", "\"glyph_atlas\":"}) {
        if (!expect(json.find(key) != std::string::npos, key)) {
            tessera::testing::err() << json << "\n";
            return 1;
        }
    }
    if (!expect(json.find('\n') == std::string::npos && json.front() == '{' && json.back() == '}',
                "one JSON object on one line")) {
        return 1;
    }
    const std::string with_main = tessera::app::format_bench_json("unit", stats, 2, 99.0);
    return expect(with_main.find("\"first_frame_ms_since_main\":1000.000") != std::string::npos,
                  "first frame measured from the main stamp")
               ? 0
               : 1;
}
