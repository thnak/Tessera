// SPDX-License-Identifier: MIT
//
// The Media Foundation capability table (issue #1301): what `can_decode` answers on Windows for a
// declared type, for an extension and for a source that says nothing. Pure, so every lane runs it.

#include "mf_capabilities.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string_view>

namespace {

using tessera::platform::windows::is_network_source;
using tessera::platform::windows::media_foundation_support;
using tessera::ui::media::DecodeSupport;
using tessera::ui::media::MediaSource;

int failures = 0;

void expect(bool condition, std::string_view what) {
    if (!condition) {
        tessera::testing::err() << "FAIL: media_foundation_support: " << what << "\n";
        ++failures;
    }
}

void type(std::string_view declared, DecodeSupport wanted) {
    expect(media_foundation_support(MediaSource{"clip", std::string(declared)}) == wanted,
           declared);
}
void source(std::string_view src, DecodeSupport wanted) {
    expect(media_foundation_support(MediaSource{std::string(src), {}}) == wanted, src);
}

} // namespace

int main() {
    type("video/mp4; codecs=\"avc1.42E01E, mp4a.40.2\"", DecodeSupport::Probably);
    type("Video/MP4; codecs=\"AVC1.640028\"", DecodeSupport::Probably);
    type("audio/mp4; codecs=mp4a.40.5", DecodeSupport::Probably);
    type("audio/mpeg", DecodeSupport::Probably);
    type("video/mp4", DecodeSupport::Maybe);
    type("video/mp4; codecs=\"hvc1.1.6.L93.B0, mp4a.40.2\"", DecodeSupport::Maybe);
    type("video/webm; codecs=\"vp9, opus\"", DecodeSupport::Maybe);
    type("video/mp4; codecs=\"avc1.42E01E, nonsense\"", DecodeSupport::No);
    type("video/ogg", DecodeSupport::No);
    type("application/vnd.apple.mpegurl", DecodeSupport::No);

    source("C:\\media\\Trailer.MP4", DecodeSupport::Maybe);
    source("song.mp3", DecodeSupport::Maybe);
    source("https://example.com/live.m3u8?token=a.mp4", DecodeSupport::No);
    source("https://example.com/v?id=7", DecodeSupport::Maybe);
    source("folder.mpd/clip", DecodeSupport::Maybe);

    expect(is_network_source("HTTPS://example.com/a.mp4") && is_network_source("http://a/b") &&
               !is_network_source("https.mp4") && !is_network_source("C:/a.mp4"),
           "network sources by scheme");
    return failures == 0 ? 0 : 1;
}
