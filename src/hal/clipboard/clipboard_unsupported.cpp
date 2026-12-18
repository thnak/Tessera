// SPDX-License-Identifier: MIT

#include "clipboard_internal.hpp"

namespace tessera::hal {

// Non-Windows/non-Android platforms: the clipboard backend is deferred this slice. Linux/X11 needs
// the selection protocol (owner/window/INCR transfer), macOS uses NSPasteboard; all report
// Unsupported until their slices land, so cut/paste are clean no-ops instead of silent failures.
namespace detail {
std::unique_ptr<Clipboard> create_platform_clipboard() {
    return std::make_unique<UnsupportedClipboard>();
}
} // namespace detail

} // namespace tessera::hal
