// SPDX-License-Identifier: MIT
//
// The app-framework services the Android shell owns (issue #1160): the `ShellService` over the
// Android back end, with the I/O worker and the completion queue it needs.
//
// Why a struct and not four members of `Shell`: the four have one lifetime and one destruction
// order (service, back end, executor, queue), and `stop_host` has to be able to leak them together
// with a render thread it could not join (the leaked host's loop still points at the queue). One
// owner makes that a single `release()`.
//
// Pure C++: the launcher it injects is `android_open_url`, the JNI bridge. The back end, the
// service and the completion path are the host-tested `appfw_shell_android` code.

#pragma once

#include "open_url_bridge.hpp"
#include "shell_android.hpp"
#include "tessera/appfw/shell.hpp"
#include "tessera/appfw/shell_backend.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/worker_io_executor.hpp"

#include <memory>

namespace tessera::android_shell {

struct ShellServices {
    // Declaration order is destruction order in reverse: the service goes first (it shares its impl
    // with in-flight operations), then the back end, then the executor (joins its workers, so no
    // completion can be posted after this), and the queue last.
    tessera::runtime::CompletionQueue completions;
    tessera::runtime::WorkerIoExecutor io{completions};
    std::unique_ptr<tessera::appfw::ShellBackend> backend =
        tessera::appfw::create_android_shell_backend(io, completions, &android_open_url);
    tessera::appfw::ShellService service{tessera::appfw::ShellConfig{}, *backend, completions};
};

} // namespace tessera::android_shell
