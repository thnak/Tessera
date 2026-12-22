// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string_view>

namespace tessera::ui::media {

// What a `Video`/`AudioPlayer` handler receives (docs/specs/media-components-v1.md section 4): one
// struct for every media event, of which each event's payload record names the fields it fills. The
// text is borrowed for the call.
struct MediaEventInfo {
    double position = 0.0;
    double duration = 0.0; // infinite for a live source
    double buffered = 0.0;
    double seekable_start = 0.0;
    double seekable_end = 0.0;
    double live_latency = 0.0; // 0 for a source that is not live
    double rate = 1.0;
    double volume = 1.0;
    std::int32_t width = 0;
    std::int32_t height = 0;
    bool is_live = false;
    bool playing = false;
    bool buffering = false;
    bool stalled = false;
    bool muted = false;
    std::string_view quality;
    std::string_view variant;
    std::string_view audio_track;
    std::string_view code; // `media_error_code_name`
    std::string_view message;
};

} // namespace tessera::ui::media
