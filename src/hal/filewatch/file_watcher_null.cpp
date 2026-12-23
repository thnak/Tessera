// SPDX-License-Identifier: MIT

#include "tessera/hal/file_watcher.hpp"

namespace tessera::hal {

// No backend on this platform: every owner polls.
std::unique_ptr<FileWatcher> create_native_file_watcher() {
    return nullptr;
}

} // namespace tessera::hal
