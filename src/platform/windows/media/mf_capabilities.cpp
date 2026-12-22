// SPDX-License-Identifier: MIT

#include "mf_capabilities.hpp"
#include "tessera/ui/media/media_registry.hpp"

#include <algorithm>
#include <array>
#include <string>

namespace tessera::platform::windows {
namespace {

using ui::media::DecodeSupport;

struct Entry {
    std::string_view name;
    DecodeSupport support;
};

constexpr std::array kContainers{
    Entry{"video/mp4", DecodeSupport::Probably},    Entry{"audio/mp4", DecodeSupport::Probably},
    Entry{"audio/mpeg", DecodeSupport::Probably},   Entry{"audio/mp3", DecodeSupport::Probably},
    Entry{"audio/x-m4a", DecodeSupport::Probably},  Entry{"video/quicktime", DecodeSupport::Maybe},
    Entry{"audio/aac", DecodeSupport::Maybe},       Entry{"audio/wav", DecodeSupport::Maybe},
    Entry{"audio/x-wav", DecodeSupport::Maybe},     Entry{"audio/flac", DecodeSupport::Maybe},
    Entry{"video/webm", DecodeSupport::Maybe},      Entry{"audio/webm", DecodeSupport::Maybe},
    Entry{"video/x-matroska", DecodeSupport::Maybe}};

// By the part of the codec name before its profile. `mp4a` is decided in `codec_support`.
constexpr std::array kCodecs{
    Entry{"avc1", DecodeSupport::Probably}, Entry{"avc3", DecodeSupport::Probably},
    Entry{"mp3", DecodeSupport::Probably},  Entry{"hvc1", DecodeSupport::Maybe},
    Entry{"hev1", DecodeSupport::Maybe},    Entry{"vp09", DecodeSupport::Maybe},
    Entry{"vp9", DecodeSupport::Maybe},     Entry{"vp8", DecodeSupport::Maybe},
    Entry{"av01", DecodeSupport::Maybe},    Entry{"opus", DecodeSupport::Maybe},
    Entry{"flac", DecodeSupport::Maybe},    Entry{"ac-3", DecodeSupport::Maybe},
    Entry{"ec-3", DecodeSupport::Maybe}};

struct Extension {
    std::string_view name;
    std::string_view mime;
};
constexpr std::array kExtensions{
    Extension{"mp4", "video/mp4"}, Extension{"m4v", "video/mp4"}, Extension{"m4a", "audio/mp4"},
    Extension{"mp3", "audio/mpeg"}, Extension{"mov", "video/quicktime"},
    Extension{"aac", "audio/aac"}, Extension{"wav", "audio/wav"}, Extension{"flac", "audio/flac"},
    Extension{"webm", "video/webm"}, Extension{"mkv", "video/x-matroska"},
    // Known, and not playable: the streaming engine's (ADR-138 section 5), or another container.
    Extension{"m3u8", "application/vnd.apple.mpegurl"}, Extension{"mpd", "application/dash+xml"},
    Extension{"ogg", "audio/ogg"}, Extension{"ogv", "video/ogg"}};

[[nodiscard]] std::string lowered(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](char letter) {
        return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
    });
    return out;
}

template<std::size_t Size>
[[nodiscard]] DecodeSupport look_up(const std::array<Entry, Size>& table, std::string_view name) {
    const auto found = std::find_if(table.begin(), table.end(),
                                    [name](const Entry& entry) { return entry.name == name; });
    return found != table.end() ? found->support : DecodeSupport::No;
}

[[nodiscard]] DecodeSupport codec_support(std::string_view codec) {
    const std::string name = lowered(codec);
    const std::string_view family = std::string_view(name).substr(0, name.find('.'));
    if (family != "mp4a") {
        return look_up(kCodecs, family);
    }
    // AAC-LC, HE-AAC and HE-AACv2 (object types 2, 5 and 29), and MP3 in MP4.
    for (const std::string_view known :
         {"mp4a", "mp4a.40", "mp4a.40.2", "mp4a.40.02", "mp4a.40.5", "mp4a.40.05", "mp4a.40.29",
          "mp4a.67", "mp4a.69", "mp4a.6b"}) {
        if (name == known) {
            return DecodeSupport::Probably;
        }
    }
    return DecodeSupport::Maybe;
}

// The extension of the last path segment, without a query or fragment.
[[nodiscard]] std::string extension_of(std::string_view src) {
    if (is_network_source(src)) {
        src = src.substr(0, src.find_first_of("?#"));
    }
    const std::size_t segment = src.find_last_of("/\\");
    const std::string_view name = segment == std::string_view::npos ? src : src.substr(segment + 1);
    const std::size_t dot = name.rfind('.');
    return dot == std::string_view::npos ? std::string{} : lowered(name.substr(dot + 1));
}

} // namespace

bool is_network_source(std::string_view src) noexcept {
    const std::string scheme = lowered(src.substr(0, 8));
    return scheme.starts_with("https://") || scheme.starts_with("http://");
}

DecodeSupport media_foundation_support(const ui::media::MediaSource& source) {
    const ui::media::MediaTypeParts type = ui::media::parse_media_type(source.type);
    if (type.mime.empty()) {
        const std::string extension = extension_of(source.src);
        const auto known =
            std::find_if(kExtensions.begin(), kExtensions.end(),
                         [&extension](const Extension& entry) { return entry.name == extension; });
        if (known == kExtensions.end()) {
            return DecodeSupport::Maybe; // only the bytes can tell
        }
        // The container says nothing about the codecs in it.
        return std::min(look_up(kContainers, known->mime), DecodeSupport::Maybe);
    }
    DecodeSupport support = look_up(kContainers, type.mime);
    if (type.codecs.empty()) {
        return type.mime == "audio/mpeg" || type.mime == "audio/mp3"
                   ? support
                   : std::min(support, DecodeSupport::Maybe);
    }
    std::string_view rest = type.codecs;
    while (support != DecodeSupport::No && !rest.empty()) {
        const std::size_t comma = rest.find(',');
        std::string_view codec = rest.substr(0, comma);
        rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
        const std::size_t first = codec.find_first_not_of(' ');
        if (first == std::string_view::npos) {
            continue;
        }
        codec = codec.substr(first, codec.find_last_not_of(' ') - first + 1);
        support = std::min(support, codec_support(codec));
    }
    return support;
}

} // namespace tessera::platform::windows
