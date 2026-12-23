// SPDX-License-Identifier: MIT

#include "gst_capabilities.hpp"
#include "tessera/ui/media/media_registry.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <string>

namespace tessera::platform::gstreamer {
namespace {

using ui::media::DecodeSupport;

struct Named {
    std::string_view name;
    Format format;
};

constexpr std::array kContainers{Named{"video/mp4", Format::Mp4},
                                 Named{"audio/mp4", Format::Mp4},
                                 Named{"audio/x-m4a", Format::Mp4},
                                 Named{"video/quicktime", Format::Mp4},
                                 Named{"video/webm", Format::Matroska},
                                 Named{"audio/webm", Format::Matroska},
                                 Named{"video/x-matroska", Format::Matroska},
                                 Named{"video/ogg", Format::Ogg},
                                 Named{"audio/ogg", Format::Ogg},
                                 Named{"application/ogg", Format::Ogg},
                                 Named{"audio/wav", Format::Wav},
                                 Named{"audio/x-wav", Format::Wav},
                                 Named{"audio/mpeg", Format::MpegAudio},
                                 Named{"audio/mp3", Format::MpegAudio},
                                 Named{"audio/flac", Format::Flac},
                                 Named{"audio/aac", Format::Aac}};

// By the part of the codec name before its profile.
constexpr std::array kCodecs{Named{"avc1", Format::H264},     Named{"avc3", Format::H264},
                             Named{"hvc1", Format::Hevc},     Named{"hev1", Format::Hevc},
                             Named{"vp8", Format::Vp8},       Named{"vp08", Format::Vp8},
                             Named{"vp9", Format::Vp9},       Named{"vp09", Format::Vp9},
                             Named{"av01", Format::Av1},      Named{"mp4a", Format::Aac},
                             Named{"mp3", Format::Mp3},       Named{"opus", Format::Opus},
                             Named{"vorbis", Format::Vorbis}, Named{"flac", Format::FlacAudio},
                             Named{"theora", Format::Theora}};

constexpr std::array kExtensions{
    Named{"mp4", Format::Mp4},   Named{"m4v", Format::Mp4},       Named{"m4a", Format::Mp4},
    Named{"mov", Format::Mp4},   Named{"webm", Format::Matroska}, Named{"mkv", Format::Matroska},
    Named{"ogg", Format::Ogg},   Named{"ogv", Format::Ogg},       Named{"oga", Format::Ogg},
    Named{"opus", Format::Ogg},  Named{"wav", Format::Wav},       Named{"mp3", Format::MpegAudio},
    Named{"flac", Format::Flac}, Named{"aac", Format::Aac}};

[[nodiscard]] std::string lowered(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](char letter) {
        return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
    });
    return out;
}

template<std::size_t Size>
[[nodiscard]] std::optional<Format> look_up(const std::array<Named, Size>& table,
                                            std::string_view name) {
    const auto found = std::find_if(table.begin(), table.end(),
                                    [name](const Named& entry) { return entry.name == name; });
    return found != table.end() ? std::optional(found->format) : std::nullopt;
}

[[nodiscard]] bool has(FormatMask installed, std::optional<Format> format) noexcept {
    return format && (installed & format_bit(*format)) != 0;
}

[[nodiscard]] std::optional<Format> codec_format(std::string_view codec) {
    const std::string name = lowered(codec);
    // MP3 in MP4 has its own object types.
    if (name == "mp4a.69" || name == "mp4a.6b") {
        return Format::Mp3;
    }
    return look_up(kCodecs, std::string_view(name).substr(0, name.find('.')));
}

// The extension of the last path segment, without a query or fragment.
[[nodiscard]] std::string extension_of(std::string_view src) {
    if (is_network_source(src)) {
        src = src.substr(0, src.find_first_of("?#"));
    }
    const std::size_t segment = src.find_last_of('/');
    const std::string_view name = segment == std::string_view::npos ? src : src.substr(segment + 1);
    const std::size_t dot = name.rfind('.');
    return dot == std::string_view::npos ? std::string{} : lowered(name.substr(dot + 1));
}

} // namespace

bool is_network_source(std::string_view src) noexcept {
    const std::string scheme = lowered(src.substr(0, 8));
    return scheme.starts_with("https://") || scheme.starts_with("http://");
}

DecodeSupport gstreamer_support(const ui::media::MediaSource& source, FormatMask installed) {
    const ui::media::MediaTypeParts type = ui::media::parse_media_type(source.type);
    if (type.mime.empty()) {
        const std::string extension = extension_of(source.src);
        if (extension == "m3u8" || extension == "mpd") {
            return DecodeSupport::No;
        }
        const std::optional<Format> container = look_up(kExtensions, extension);
        if (!container) {
            return installed != 0 ? DecodeSupport::Maybe : DecodeSupport::No; // the bytes tell
        }
        return has(installed, container) ? DecodeSupport::Maybe : DecodeSupport::No;
    }
    const std::optional<Format> container = look_up(kContainers, type.mime);
    if (!has(installed, container)) {
        return DecodeSupport::No;
    }
    if (type.codecs.empty()) {
        // A container says nothing about its codecs; a bare MP3 or AAC stream is its codec.
        return container == Format::MpegAudio && has(installed, Format::Mp3)
                   ? DecodeSupport::Probably
                   : DecodeSupport::Maybe;
    }
    std::string_view rest = type.codecs;
    while (!rest.empty()) {
        const std::size_t comma = rest.find(',');
        std::string_view codec = rest.substr(0, comma);
        rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
        const std::size_t first = codec.find_first_not_of(' ');
        if (first == std::string_view::npos) {
            continue;
        }
        codec = codec.substr(first, codec.find_last_not_of(' ') - first + 1);
        if (container == Format::Wav && codec == "1") {
            continue; // PCM
        }
        if (!has(installed, codec_format(codec))) {
            return DecodeSupport::No;
        }
    }
    return DecodeSupport::Probably;
}

} // namespace tessera::platform::gstreamer
