// SPDX-License-Identifier: MIT
//
// OS priority hints for the background I/O lane (issue #1859, ADR-147 decision 3).
//
// The executor applies a *thread* hint once at the start of each background worker:
//
//   * Linux: `ioprio_set` idle class (and a best-effort low CPU nice value). The kernel applies a
//     thread's I/O class to the synchronous reads and writes it issues, so no per-handle arm is
//     needed and `apply_file_io_priority` is a no-op there.
//   * Windows: `THREAD_MODE_BACKGROUND_BEGIN` lowers the thread's CPU and I/O priority; a file
//     system that opens a handle on such a thread also calls `apply_file_io_priority`, which sets
//     `FileIoPriorityHintInfo` to the very-low hint on that handle.
//
// Every hint is **best effort**: a refusal (an unprivileged container, an unsupported kernel) is
// counted by the executor and never fails the work. The seam is an interface so unit tests inject
// a fake and never call the OS; `make_native_io_priority_hints` is the production provider.

#pragma once

#include <cstdint>
#include <memory>

namespace tessera::hal {

enum class IoPriorityClass : std::uint8_t {
    Normal = 0,
    Background = 1,
};

// The injectable seam. `set_thread_class` applies the class to the calling thread and remembers it
// for `apply_file_io_priority`; it returns false when the platform refused or does not support the
// hint. Implementations must be safe to call from any thread (each call acts on its caller).
class IoPriorityHints {
public:
    virtual ~IoPriorityHints() = default;
    IoPriorityHints(const IoPriorityHints&) = delete;
    IoPriorityHints& operator=(const IoPriorityHints&) = delete;

    [[nodiscard]] virtual bool set_thread_class(IoPriorityClass hint) noexcept = 0;

protected:
    IoPriorityHints() = default;
};

// The process's native provider. Never null; on a platform without a hint every call answers false
// so the executor counts it and carries on.
[[nodiscard]] std::unique_ptr<IoPriorityHints> make_native_io_priority_hints();

// Best-effort per-handle hint, called by a file system after it opens a handle (Windows only in
// effect). It consults the calling thread's class and leaves the handle alone when the thread is
// Normal. The handle is borrowed and stays owned by the caller.
[[nodiscard]] bool apply_file_io_priority(std::intptr_t native_handle) noexcept;

// True while the calling thread is in the Background class (set by `set_thread_class`).
[[nodiscard]] bool thread_is_background_priority() noexcept;

} // namespace tessera::hal
