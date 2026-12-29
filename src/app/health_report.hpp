// SPDX-License-Identifier: MIT
//
// The window group's updater health report: once per process, on an I/O worker. Private header.

#pragma once

#include "tessera/app/health_report.hpp"
#include "tessera/runtime/async.hpp"

#include <memory>
#include <string>

namespace tessera::runtime {
class WorkerIoExecutor;
}

namespace tessera::app::detail {

class HealthReporter {
public:
    // Reads the working directory, which the launcher sets to the running slot. No file I/O: a
    // directory that is not `<root>/slots/<a|b>` makes every later call a no-op.
    explicit HealthReporter(HealthReport mode);
    ~HealthReporter(); // waits for a report in flight, up to the executor's deadline
    HealthReporter(const HealthReporter&) = delete;
    HealthReporter& operator=(const HealthReporter&) = delete;

    // UI thread. The driver's call after every presented frame.
    void frame_presented() noexcept {
        if (automatic_ && due_) {
            report();
        }
    }
    // UI thread. Queues the report; later calls do nothing.
    void report() noexcept;

private:
    std::string slot_dir_;
    bool automatic_ = false;
    bool due_ = false;
    runtime::CompletionQueue completions_{1};
    std::unique_ptr<runtime::WorkerIoExecutor> executor_; // after the queue it posts to
};

} // namespace tessera::app::detail
