// SPDX-License-Identifier: MIT
//
// Latest-wins coalescing for settings-style writes (issue #1859, ADR-147 decision 5).
//
// A settings screen saves on every keystroke; serialising N writes makes the last one wait behind
// every intermediate value. This wrapper keeps at most one write in flight per entry and one
// pending value beside it:
//
//   * a save that arrives while a write is in flight replaces the pending value (the intermediate
//     values are never submitted) and joins that value's completion list;
//   * when the in-flight write completes, its own callers see its result and the newest pending
//     value is submitted;
//   * every completion is invoked exactly once, with the outcome of the write that carried its
//     value (or the write that replaced it). A submit the executor refuses completes as `Busy`;
//     the coalescer never silently drops a "saving" completion.
//
// It runs on the thread that drains the completion queue (the UI thread) and takes no lock. The
// coalescer must be destroyed before the executor drains its last completion: a late completion
// locks a weak reference and does nothing once it is gone.

#pragma once

#include "tessera/appfw/storage.hpp"
#include "tessera/runtime/async.hpp"

#include <cstddef>
#include <memory>
#include <string>

namespace tessera::appfw {

class SettingsSaveCoalescer {
public:
    struct Stats {
        // Writes actually handed to `Storage` (the coalesced-away values are not counted here).
        std::size_t submitted = 0;
        // Saves that replaced a pending value instead of starting another write.
        std::size_t coalesced = 0;
        // Submissions the executor refused. Their completions were still invoked (as `Busy`).
        std::size_t rejected = 0;
        // Storage writes that succeeded / failed, counted once per write.
        std::size_t completed = 0;
        std::size_t failed = 0;
    };

    // `storage` is borrowed and must outlive the coalescer.
    explicit SettingsSaveCoalescer(Storage& storage);
    ~SettingsSaveCoalescer();

    SettingsSaveCoalescer(const SettingsSaveCoalescer&) = delete;
    SettingsSaveCoalescer& operator=(const SettingsSaveCoalescer&) = delete;

    // Saves `values` under `name`, replacing a value still waiting behind an in-flight write.
    // Returns false only when the write could not even be queued (the executor refused it or the
    // token was already cancelled); the completion has then already run with `Busy`/`Cancelled`.
    // When it returns true, `completion` runs exactly once, on the draining thread.
    bool save(std::string name, Settings values, runtime::CancellationToken token,
              Storage::StatusCallback completion);

    [[nodiscard]] Stats stats() const;

private:
    struct Core;
    std::shared_ptr<Core> core_;
};

} // namespace tessera::appfw
