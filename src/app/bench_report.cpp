// SPDX-License-Identifier: MIT

#include "tessera/app/bench_report.hpp"
#include "tessera/diagnostics/memory.hpp"

#include <cstdio>
#include <fstream>
#include <string>

namespace tessera::app {

namespace {

void number(std::string& out, double value) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.3f", value);
    out += buf;
}

void integer(std::string& out, std::uint64_t value) {
    out += std::to_string(value);
}

void optional_ms(std::string& out, double value) {
    if (value < 0.0) {
        out += "null";
    } else {
        number(out, value);
    }
}

} // namespace

std::string format_bench_json(std::string_view app, const WindowFrameStats& stats,
                              std::uint32_t warmup, double main_start_seconds) {
    const FrameTimeSummary& times = stats.frame_times;
    std::string out = "{\"app\":\"";
    out += app;
    out += "\",\"rhi\":\"vulkan\",\"first_frame_ms_since_main\":";
    const bool presented = times.first_present_seconds > 0.0;
    optional_ms(out, main_start_seconds >= 0.0 && presented
                         ? (times.first_present_seconds - main_start_seconds) * 1000.0
                         : -1.0);
    out += ",\"first_frame_ms_since_process_start\":";
    optional_ms(out, times.first_present_ms_since_process_start);
    out += ",\"frames\":";
    integer(out, times.intervals);
    out += ",\"warmup\":";
    integer(out, warmup);
    out += ",\"painted\":";
    integer(out, stats.frames);
    out += ",\"presented\":";
    integer(out, stats.presented);
    out += ",\"idle_waits\":";
    integer(out, stats.idle_waits);
    out += ",\"frame_ms\":{\"mean\":";
    number(out, times.mean_ms);
    out += ",\"p50\":";
    number(out, times.p50_ms);
    out += ",\"p95\":";
    number(out, times.p95_ms);
    out += ",\"p99\":";
    number(out, times.p99_ms);
    out += ",\"max\":";
    number(out, times.max_ms);
    out += "},\"process_memory\":{\"resident_bytes\":";
    integer(out, stats.process_memory.resident_bytes);
    out += ",\"peak_resident_bytes\":";
    integer(out, stats.process_memory.peak_resident_bytes);
    out += "},\"gpu_memory\":{\"buffer_bytes\":";
    integer(out, stats.gpu_memory.buffer_bytes);
    out += ",\"image_bytes\":";
    integer(out, stats.gpu_memory.image_bytes);
    out += ",\"block_bytes\":";
    integer(out, stats.gpu_memory.block_bytes);
    out += ",\"allocation_bytes\":";
    integer(out, stats.gpu_memory.allocation_bytes);
    out += ",\"category_bytes\":{";
    for (std::size_t i = 0; i < diagnostics::kGpuMemoryCategoryCount; ++i) {
        out += i == 0 ? "\"" : ",\"";
        out += diagnostics::gpu_category_name(i);
        out += "\":";
        integer(out, stats.gpu_memory.category_bytes[i]);
    }
    out += "}}}";
    return out;
}

bool write_bench_report(std::string_view path, std::string_view json) {
    if (path == "-") {
        std::fwrite(json.data(), 1, json.size(), stdout);
        std::fputc('\n', stdout);
        std::fflush(stdout);
        return true;
    }
    std::ofstream file{std::string(path), std::ios::binary};
    if (!file) {
        return false;
    }
    file << json << '\n';
    return static_cast<bool>(file);
}

} // namespace tessera::app
