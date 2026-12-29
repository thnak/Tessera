// SPDX-License-Identifier: MIT
//
// The app-facing updater: `check` and `download` on the background I/O lane (ADR-147), answers on
// the UI thread. Use it from the UI thread only. One operation at a time.
#pragma once

#include "tessera/appfw/update/engine.hpp"
#include "tessera/runtime/io_task_executor.hpp"

#include <expected>
#include <functional>
#include <memory>

namespace tessera::appfw::update {

struct DownloadProgress {
    std::uint64_t done = 0;
    std::uint64_t total = 0;
};

class UpdateClient {
public:
    using CheckCallback = std::function<void(std::expected<CheckResult, UpdateError>)>;
    using StageCallback = std::function<void(std::expected<void, UpdateError>)>;

    // Both must outlive the last completion; the engine must not be used elsewhere meanwhile.
    UpdateClient(std::shared_ptr<UpdateEngine> engine, runtime::IoTaskExecutor& executor);
    // Cancels what runs; its callback is then not called.
    ~UpdateClient();
    UpdateClient(const UpdateClient&) = delete;
    UpdateClient& operator=(const UpdateClient&) = delete;

    // False when busy, in the wrong phase, or the executor is full: the callback is not called.
    bool check(CheckCallback done);
    // Downloads and stages the offer of the last `check`. Automatic by default: applying is what
    // needs the user (`approve_staged`).
    bool download(StageCallback done);
    void cancel();

    [[nodiscard]] ClientPhase phase() const noexcept;
    [[nodiscard]] DownloadProgress progress() const noexcept;

private:
    struct State;
    std::shared_ptr<State> state_;
    runtime::IoTaskExecutor& executor_;
};

} // namespace tessera::appfw::update
