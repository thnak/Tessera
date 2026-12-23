// SPDX-License-Identifier: MIT
//
// `gst_init` and the list of what the installed plugins can read, once per process. Both scan the
// plugin registry, which can take seconds on a first run, so neither happens on the UI thread.

#pragma once

#include "gst_api.hpp"
#include "gst_capabilities.hpp"

#include <optional>

namespace tessera::platform::gstreamer {

// Blocks until GStreamer is initialised; any thread but the UI thread. Null when it is absent or
// refuses to start.
[[nodiscard]] const GstApi* initialized_gst() noexcept;

// Empty while nobody has finished `initialized_gst`; 0 when nothing can be played. Never blocks.
[[nodiscard]] std::optional<FormatMask> installed_formats() noexcept;

} // namespace tessera::platform::gstreamer
