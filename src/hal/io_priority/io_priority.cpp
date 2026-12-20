// SPDX-License-Identifier: MIT
//
// The native half of the background-lane priority hints (issue #1859, ADR-147 decision 3). All of
// it is best effort: a refusal is reported as false and the executor counts it; no path throws.
//
// The thread-local flag is what lets a file system apply a per-handle hint without knowing which
// lane it is running on: the executor marks the worker thread Background once, and every handle
// that thread opens afterwards inherits the hint.

#include "tessera/hal/io_priority.hpp"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#elif defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace tessera::hal {
namespace {

thread_local bool tl_background = false;

[[nodiscard]] bool set_thread_class_impl(IoPriorityClass hint) noexcept {
#if defined(_WIN32)
    const int mode = hint == IoPriorityClass::Background ? THREAD_MODE_BACKGROUND_BEGIN
                                                         : THREAD_MODE_BACKGROUND_END;
    // `THREAD_MODE_BACKGROUND_BEGIN`/`END` must be applied to the calling thread; the pseudo
    // handle is exactly that.
    if (::SetThreadPriority(::GetCurrentThread(), mode) == 0) {
        return false;
    }
    tl_background = hint == IoPriorityClass::Background;
    return true;
#elif defined(__linux__)
    tl_background = hint == IoPriorityClass::Background;
    // IOPRIO_CLASS_IDLE = 3, IOPRIO_CLASS_BE = 2, IOPRIO_WHO_PROCESS = 1; the priority value packs
    // the class in the high bits (shift 13) with a zero data field.
    constexpr long kWhoProcess = 1;
    constexpr long kClassShift = 13;
    const long io_class = hint == IoPriorityClass::Background ? 3 : 2;
    const long io_value = io_class << kClassShift;
#if defined(SYS_ioprio_set)
    const long io_result = ::syscall(SYS_ioprio_set, kWhoProcess, 0, io_value);
#else
    const long io_result = -1;
#endif
    if (hint == IoPriorityClass::Background) {
        // Lowering the thread's CPU share is a separate, independent courtesy: nice 19 needs no
        // privilege, and an environment that refuses it still gets the I/O class above.
        (void)::setpriority(PRIO_PROCESS, 0, 19);
    } else {
        (void)::setpriority(PRIO_PROCESS, 0, 0);
    }
    return io_result == 0;
#else
    (void)hint;
    return false;
#endif
}

} // namespace

namespace detail {

class NativeIoPriorityHints final : public IoPriorityHints {
public:
    [[nodiscard]] bool set_thread_class(IoPriorityClass hint) noexcept override {
        return set_thread_class_impl(hint);
    }
};

} // namespace detail

std::unique_ptr<IoPriorityHints> make_native_io_priority_hints() {
    return std::make_unique<detail::NativeIoPriorityHints>();
}

bool apply_file_io_priority(std::intptr_t native_handle) noexcept {
#if defined(_WIN32)
    if (!tl_background) {
        return true;
    }
    FILE_IO_PRIORITY_HINT_INFO info{};
    info.PriorityHint = IoPriorityHintVeryLow;
    return ::SetFileInformationByHandle(reinterpret_cast<HANDLE>(native_handle),
                                        FileIoPriorityHintInfo, &info, sizeof(info)) != FALSE;
#else
    // POSIX applies the calling thread's ioprio class to the I/O it issues, so there is nothing
    // handle-specific to do. A platform without the hint (macOS, Emscripten) is also a no-op.
    (void)native_handle;
    return true;
#endif
}

bool thread_is_background_priority() noexcept {
    return tl_background;
}

} // namespace tessera::hal
