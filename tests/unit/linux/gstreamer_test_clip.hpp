// SPDX-License-Identifier: MIT
//
// Clips for the GStreamer tests (issue #1303), written by the installed plugins when a test runs:
// no video file is committed, and a machine without the plugins skips.

#pragma once

#include <string>

namespace tessera::testing::media {

// Red Motion-JPEG pictures, 64x48 at 30 fps, and 16-bit PCM at 48 kHz stereo, one second in a
// QuickTime file. `tags` goes to `taginject` (a phone's orientation). False without the plugins.
[[nodiscard]] bool write_gstreamer_clip(const std::string& path, const std::string& tags = {});

} // namespace tessera::testing::media
