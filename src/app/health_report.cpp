// SPDX-License-Identifier: MIT

#include "health_report.hpp"
#include "tessera/app/window.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/appfw/update/install_settings.hpp"
#include "tessera/runtime/worker_io_executor.hpp"
#include "window_impl.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <thread>
#include <utility>

namespace tessera::app {
namespace detail {
namespace {

namespace update = tessera::appfw::update;

// The launcher or an update download may hold the state lock for a moment.
constexpr int kBusyAttempts = 20;
constexpr std::chrono::milliseconds kBusyPause{50};

// Worker thread.
void confirm(const std::string& slot_dir) {
    const auto files = tessera::hal::create_native_file_system();
    const auto host = update::native_update_host();
    for (int attempt = 1;; ++attempt) {
        const auto reported = update::report_healthy(*files, *host, slot_dir);
        if (reported) {
            return;
        }
        if (reported.error().code != update::UpdateErrorCode::Busy || attempt >= kBusyAttempts) {
            std::fprintf(stderr, "TESSERA_UPDATE_HEALTH: %s: %s\n", reported.error().rule.c_str(),
                         reported.error().message.c_str());
            return;
        }
        std::this_thread::sleep_for(kBusyPause);
    }
}

} // namespace

HealthReporter::HealthReporter(HealthReport mode)
    : automatic_(mode == HealthReport::AfterFirstFrame) {
    std::error_code error;
    const std::filesystem::path here = std::filesystem::current_path(error);
    if (error || (here.filename() != "a" && here.filename() != "b") ||
        here.parent_path().filename() != "slots") {
        return;
    }
    const std::u8string text = here.u8string();
    slot_dir_.assign(text.begin(), text.end());
    due_ = true;
}

HealthReporter::~HealthReporter() = default;

void HealthReporter::report() noexcept {
    if (!due_) {
        return;
    }
    due_ = false;
    try {
        runtime::WorkerIoExecutor::Config config;
        config.max_in_flight = 1;
        config.workers = 1;
        config.background_max_in_flight = 1;
        executor_ = std::make_unique<runtime::WorkerIoExecutor>(completions_, config);
        runtime::IoTask task;
        task.work = [slot_dir = slot_dir_] { confirm(slot_dir); };
        task.lane = runtime::IoLane::Background;
        (void)executor_->post(std::move(task));
    } catch (...) {
        // Out of memory or threads: the next launch reports.
        std::fputs("TESSERA_UPDATE_HEALTH: the report could not be queued\n", stderr);
    }
}

} // namespace detail

void WindowDevice::report_healthy() noexcept {
    if (health_ != nullptr) {
        health_->report();
    }
}

void WindowHost::report_healthy() noexcept {
    impl_->group->report_healthy();
}

} // namespace tessera::app
