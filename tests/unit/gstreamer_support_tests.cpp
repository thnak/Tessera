// SPDX-License-Identifier: MIT
//
// The GStreamer capability table (issues #1301 and #1303): what `can_decode` answers for a set of
// installed plugins. Pure, so every lane runs it.

#include "gst_capabilities.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>

namespace {

using tessera::platform::gstreamer::Format;
using tessera::platform::gstreamer::format_bit;
using tessera::platform::gstreamer::FormatMask;
using tessera::platform::gstreamer::gstreamer_support;
using tessera::platform::gstreamer::is_network_source;
using tessera::ui::media::DecodeSupport;
using tessera::ui::media::MediaSource;

int failures = 0;

// A distribution's "base" and "good" plugins with H.264 and AAC.
constexpr FormatMask kInstalled = format_bit(Format::Mp4) | format_bit(Format::Matroska) |
                                  format_bit(Format::MpegAudio) | format_bit(Format::Wav) |
                                  format_bit(Format::H264) | format_bit(Format::Aac) |
                                  format_bit(Format::Mp3) | format_bit(Format::Vp8);

void expect(bool condition, std::string_view what) {
    if (!condition) {
        tessera::testing::err() << "FAIL: gstreamer_support: " << what << "\n";
        ++failures;
    }
}

void type(std::string_view declared, DecodeSupport wanted) {
    expect(gstreamer_support(MediaSource{"clip", std::string(declared)}, kInstalled) == wanted,
           declared);
}
void source(std::string_view src, DecodeSupport wanted) {
    expect(gstreamer_support(MediaSource{std::string(src), {}}, kInstalled) == wanted, src);
}

} // namespace

int main() {
    type("video/mp4; codecs=\"avc1.42E01E, mp4a.40.2\"", DecodeSupport::Probably);
    type("Video/MP4; codecs=\"AVC1.640028\"", DecodeSupport::Probably);
    type("video/webm; codecs=vp8", DecodeSupport::Probably);
    type("audio/mp4; codecs=mp4a.6B", DecodeSupport::Probably);
    type("audio/wav; codecs=1", DecodeSupport::Probably);
    type("audio/mpeg", DecodeSupport::Probably);
    type("video/mp4", DecodeSupport::Maybe);
    type("video/mp4; codecs=\"hvc1.1.6.L93.B0\"", DecodeSupport::No); // no plugin for it
    type("video/webm; codecs=\"vp8, opus\"", DecodeSupport::No);
    type("video/mp4; codecs=\"avc1.42E01E, nonsense\"", DecodeSupport::No);
    type("video/ogg", DecodeSupport::No); // no oggdemux
    type("application/vnd.apple.mpegurl", DecodeSupport::No);

    source("/media/Trailer.MP4", DecodeSupport::Maybe);
    source("clip.ogv", DecodeSupport::No);
    source("https://example.com/live.m3u8?token=a.mp4", DecodeSupport::No);
    source("https://example.com/v?id=7", DecodeSupport::Maybe);
    source("folder.mpd/clip", DecodeSupport::Maybe);
    expect(gstreamer_support(MediaSource{"clip", "video/mp4"}, 0) == DecodeSupport::No &&
               gstreamer_support(MediaSource{"clip", {}}, 0) == DecodeSupport::No,
           "nothing installed plays nothing");

    expect(is_network_source("HTTPS://example.com/a.mp4") && is_network_source("http://a/b") &&
               !is_network_source("https.mp4") && !is_network_source("/a.mp4"),
           "network sources by scheme");
    return failures == 0 ? 0 : 1;
}
