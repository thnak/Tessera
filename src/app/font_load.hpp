// SPDX-License-Identifier: MIT
//
// The window group's font faces (issue #1859, ADR-147 decision 4). Faces named by a path are read
// on an I/O worker; until they land the group's windows hold their first frame: input, window
// events and timers keep running, and nothing is laid out, painted or presented. Private header.

#pragma once

#include "tessera/runtime/async.hpp"
#include "tessera/runtime/io_task_executor.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace tessera::runtime {
class WorkerIoExecutor;
}

namespace tessera::app::detail {

// What `GroupFonts::start` loads. Borrowed members only need to live for the call, except
// `executor`, which must outlive the load.
struct FontRequest {
    const std::string& path;
    const std::vector<std::string>& extra_paths;
    std::span<const std::span<const std::uint8_t>> data; // non-empty: replaces both paths
    bool blocking = false;                               // load on the caller's thread
    runtime::IoTaskExecutor* executor = nullptr;         // null: a private worker
};

class GroupFonts {
public:
    // `wake` is called from the worker once the load has finished (the platform's process wake).
    GroupFonts(runtime::CompletionQueue::WakeFn wake, void* wake_context);
    // Cancels a pending load; a worker stuck in a read is abandoned at the executor's deadline.
    ~GroupFonts();
    GroupFonts(const GroupFonts&) = delete;
    GroupFonts& operator=(const GroupFonts&) = delete;

    // The first call wins; later ones do nothing. Faces from memory, and a `blocking` request, load
    // at once and throw as `load_font_faces` does; an empty path throws at once either way. Throws
    // `std::runtime_error` again when an earlier load already failed.
    void start(const FontRequest& request);
    // UI thread, never waits. True exactly once, when a pending load has succeeded or failed.
    [[nodiscard]] bool poll();
    [[nodiscard]] bool loading() const noexcept {
        return loading_;
    }
    [[nodiscard]] bool ready() const noexcept {
        return !faces_.empty();
    }
    [[nodiscard]] bool failed() const noexcept {
        return !error_.empty();
    }
    // The load's error, handed out once so one driver call reports it.
    [[nodiscard]] std::optional<std::string> take_error();
    [[nodiscard]] const std::vector<ui::text::FontFace>& faces() const noexcept {
        return faces_;
    }

private:
    struct Job;
    runtime::CompletionQueue completions_{4};
    std::shared_ptr<Job> job_;
    std::unique_ptr<runtime::WorkerIoExecutor> own_; // after the queue it posts to
    std::vector<ui::text::FontFace> faces_;
    std::string error_;
    bool loading_ = false;
    bool error_taken_ = false;
};

// The layout measurer of a window created before its faces exist: the host keeps this one object
// and the real measurer is installed into it. No layout runs before that.
class DeferredTextMeasurer final : public ui::text::TextMeasurer {
public:
    void install(std::shared_ptr<const ui::text::TextMeasurer> target) noexcept {
        target_ = std::move(target);
    }
    [[nodiscard]] ui::text::TextMetrics
    measure(std::string_view text, const ui::text::TextStyle& style,
            const ui::text::TextConstraints& constraints) const override {
        return target_ != nullptr ? target_->measure(text, style, constraints)
                                  : ui::text::TextMetrics{};
    }

private:
    std::shared_ptr<const ui::text::TextMeasurer> target_;
};

// One window's hold on its first frame.
struct FontHold {
    bool active = false;
    bool frame_due = false; // set when the hold ends, consumed by the frame decision
    std::shared_ptr<DeferredTextMeasurer> measurer; // null when the app named its own
};

} // namespace tessera::app::detail
