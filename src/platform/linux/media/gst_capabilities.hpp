// SPDX-License-Identifier: MIT
//
// What the GStreamer provider says it can play (issues #1301 and #1303). Unlike Media Foundation,
// the answer depends on the plugins the user installed, so the provider looks them up once
// (`gst_runtime`) and this pure function turns the result into an answer. No GStreamer header, so
// every lane tests it.

#pragma once

#include "tessera/ui/media/media_types.hpp"

#include <cstdint>
#include <string_view>

namespace tessera::platform::gstreamer {

// One container or codec the installed plugins can read.
enum class Format : std::uint8_t {
    // containers
    Mp4,
    Matroska, // WebM too
    Ogg,
    Wav,
    MpegAudio, // a bare .mp3
    Flac,
    // codecs
    H264,
    Hevc,
    Vp8,
    Vp9,
    Av1,
    Aac,
    Mp3,
    Opus,
    Vorbis,
    FlacAudio,
    Theora,
    Count,
};

using FormatMask = std::uint32_t;

[[nodiscard]] constexpr FormatMask format_bit(Format format) noexcept {
    return FormatMask{1} << static_cast<std::uint8_t>(format);
}

// `http:` or `https:`: read through the app's network client.
[[nodiscard]] bool is_network_source(std::string_view src) noexcept;

// `No` when the container or a declared codec has no plugin, or the source is a streaming
// manifest (ADR-138 section 5). `Probably` when every declared codec has one.
[[nodiscard]] ui::media::DecodeSupport gstreamer_support(const ui::media::MediaSource& source,
                                                         FormatMask installed);

} // namespace tessera::platform::gstreamer
