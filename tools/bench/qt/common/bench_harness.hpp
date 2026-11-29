// SPDX-License-Identifier: MIT
// Shared measurement harness for the Qt Quick reference apps (docs/design/benchmark-vs-qt.md).
// Header-only on purpose: each app is one CMake target with no extra library.
//
// Timestamps are taken on the render thread (direct connection) so queued-delivery jitter on the
// GUI thread does not enter the frame-time series. Output is exactly one JSON line on stdout.
#pragma once

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QMetaObject>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QString>
#include <QtGlobal>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace tessera_bench {

struct Options {
    int frames = 300; // measured frames after warmup
    int warmup = 10;  // frames dropped before measuring
};

inline Options parse_options(int argc, char** argv) {
    Options o;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--frames") == 0) {
            o.frames = std::max(1, std::atoi(argv[i + 1]));
        }
        if (std::strcmp(argv[i], "--warmup") == 0) {
            o.warmup = std::max(0, std::atoi(argv[i + 1]));
        }
    }
    return o;
}

// Milliseconds since this process was created (kernel creation time), or -1 where unsupported.
inline double ms_since_process_start() {
#ifdef _WIN32
    FILETIME created{}, exited{}, kernel{}, user{}, now{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        return -1.0;
    }
    GetSystemTimePreciseAsFileTime(&now);
    auto u64 = [](const FILETIME& f) {
        return (static_cast<unsigned long long>(f.dwHighDateTime) << 32) | f.dwLowDateTime;
    };
    return static_cast<double>(u64(now) - u64(created)) / 1.0e4; // 100 ns ticks
#else
    return -1.0;
#endif
}

inline const char* graphics_api_name(QQuickWindow* w) {
    switch (w->rendererInterface()->graphicsApi()) {
    case QSGRendererInterface::Direct3D11:
        return "d3d11";
    case QSGRendererInterface::Direct3D12:
        return "d3d12";
    case QSGRendererInterface::Vulkan:
        return "vulkan";
    case QSGRendererInterface::OpenGL:
        return "opengl";
    case QSGRendererInterface::Metal:
        return "metal";
    case QSGRendererInterface::Software:
        return "software";
    default:
        return "other";
    }
}

inline double percentile(std::vector<double> sorted, double p) {
    if (sorted.empty()) {
        return 0.0;
    }
    const double rank = p * static_cast<double>(sorted.size() - 1);
    const auto lo = static_cast<std::size_t>(rank);
    const auto hi = std::min(lo + 1, sorted.size() - 1);
    return sorted[lo] + (sorted[hi] - sorted[lo]) * (rank - static_cast<double>(lo));
}

// Records first-frame latency and frame-to-frame intervals of one window, then quits the app.
// on_frame runs on the GUI thread once per measured frame (use it to drive scrolling).
class FrameRecorder {
public:
    FrameRecorder(QQuickWindow* window, const char* app, Options opts, QElapsedTimer main_timer,
                  std::function<void(int)> on_frame = {})
        : window_(window),
          app_(app),
          opts_(opts),
          main_timer_(main_timer),
          on_frame_(std::move(on_frame)) {
        QObject::connect(
            window, &QQuickWindow::frameSwapped, window, [this] { swapped(); },
            Qt::DirectConnection);
    }

    // Call after QGuiApplication::exec() returns; prints the single JSON line.
    void print_json() const {
        std::vector<double> sorted = intervals_ms_;
        std::sort(sorted.begin(), sorted.end());
        double sum = 0.0;
        for (double v : sorted) {
            sum += v;
        }
        const double mean = sorted.empty() ? 0.0 : sum / static_cast<double>(sorted.size());
        std::printf(
            "{\"app\":\"%s\",\"qt\":\"%s\",\"rhi\":\"%s\",\"first_frame_ms_since_main\":%.2f,"
            "\"first_frame_ms_since_process_start\":%s,\"frames\":%zu,\"warmup\":%d,"
            "\"frame_ms\":{\"mean\":%.3f,\"p50\":%.3f,\"p95\":%.3f,\"p99\":%.3f,\"max\":%.3f}}\n",
            app_, qVersion(), rhi_.c_str(), first_main_ms_, process_json().c_str(), sorted.size(),
            opts_.warmup, mean, percentile(sorted, 0.50), percentile(sorted, 0.95),
            percentile(sorted, 0.99), sorted.empty() ? 0.0 : sorted.back());
        std::fflush(stdout);
    }

private:
    std::string process_json() const {
        if (first_process_ms_ < 0) {
            return "null";
        }
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.2f", first_process_ms_);
        return buf;
    }

    void swapped() { // render thread
        if (done_) {
            return;
        }
        const qint64 now_ns = main_timer_.nsecsElapsed();
        if (frame_index_ == 0) {
            first_main_ms_ = static_cast<double>(now_ns) / 1.0e6;
            first_process_ms_ = ms_since_process_start();
            rhi_ = graphics_api_name(window_);
        } else if (frame_index_ > opts_.warmup) {
            intervals_ms_.push_back(static_cast<double>(now_ns - last_ns_) / 1.0e6);
        }
        last_ns_ = now_ns;
        ++frame_index_;
        const int measured = frame_index_ - 1 - opts_.warmup;
        if (measured >= opts_.frames) {
            done_ = true;
            QMetaObject::invokeMethod(
                window_, [] { QCoreApplication::quit(); }, Qt::QueuedConnection);
        } else if (on_frame_) {
            QMetaObject::invokeMethod(
                window_, [this, i = frame_index_] { on_frame_(i); }, Qt::QueuedConnection);
        }
    }

    QQuickWindow* window_;
    const char* app_;
    Options opts_;
    QElapsedTimer main_timer_;
    std::function<void(int)> on_frame_;
    std::vector<double> intervals_ms_;
    std::string rhi_ = "unknown";
    double first_main_ms_ = 0.0;
    double first_process_ms_ = -1.0;
    qint64 last_ns_ = 0;
    int frame_index_ = 0;
    bool done_ = false;
};

} // namespace tessera_bench
