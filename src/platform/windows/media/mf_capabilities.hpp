// SPDX-License-Identifier: MIT
//
// What Media Foundation is asked to play (issues #1301 and #1303), as a fixed table: the answer
// runs on the UI thread, so nothing is probed. `Probably` is the set every desktop Windows decodes
// (MP4 with H.264 and AAC, MP3). `Maybe` is what an optional system extension or a newer Windows
// adds; opening the source gives the real answer. No Windows header, so every lane tests it.

#pragma once

#include "tessera/ui/media/media_types.hpp"

#include <string_view>

namespace tessera::platform::windows {

// `http:` or `https:`: read through the app's network client.
[[nodiscard]] bool is_network_source(std::string_view src) noexcept;

[[nodiscard]] ui::media::DecodeSupport
media_foundation_support(const ui::media::MediaSource& source);

} // namespace tessera::platform::windows
