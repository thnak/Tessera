// SPDX-License-Identifier: MIT

#include "gst_runtime.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace tessera::platform::gstreamer {
namespace {

constexpr std::uint64_t kUnknown = ~std::uint64_t{0};
std::atomic<std::uint64_t> g_formats{kUnknown};

[[nodiscard]] bool has_element(const GstApi& api, const char* name) noexcept {
    GstElementFactory* const factory = api.gst_element_factory_find(name);
    if (factory == nullptr) {
        return false;
    }
    api.gst_object_unref(factory);
    return true;
}

// Without these no pipeline can be built, whatever the codecs.
[[nodiscard]] bool has_base_elements(const GstApi& api) noexcept {
    for (const char* name : {"appsink", "appsrc", "audioconvert", "audioresample", "decodebin",
                             "fakesink", "filesrc", "queue", "videoconvert"}) {
        if (!has_element(api, name)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] FormatMask probe(const GstApi& api) noexcept {
    if (!has_base_elements(api)) {
        return 0;
    }
    struct Demuxer {
        Format format;
        const char* element;
    };
    struct Codec {
        Format format;
        const char* caps;
    };
    constexpr std::array kDemuxers{Demuxer{Format::Mp4, "qtdemux"},
                                   Demuxer{Format::Matroska, "matroskademux"},
                                   Demuxer{Format::Ogg, "oggdemux"},
                                   Demuxer{Format::Wav, "wavparse"},
                                   Demuxer{Format::MpegAudio, "mpegaudioparse"},
                                   Demuxer{Format::Flac, "flacparse"}};
    constexpr std::array kCodecs{Codec{Format::H264, "video/x-h264"},
                                 Codec{Format::Hevc, "video/x-h265"},
                                 Codec{Format::Vp8, "video/x-vp8"},
                                 Codec{Format::Vp9, "video/x-vp9"},
                                 Codec{Format::Av1, "video/x-av1"},
                                 Codec{Format::Aac, "audio/mpeg, mpegversion=(int)4"},
                                 Codec{Format::Mp3, "audio/mpeg, mpegversion=(int)1, layer=(int)3"},
                                 Codec{Format::Opus, "audio/x-opus"},
                                 Codec{Format::Vorbis, "audio/x-vorbis"},
                                 Codec{Format::FlacAudio, "audio/x-flac"},
                                 Codec{Format::Theora, "video/x-theora"}};
    FormatMask mask = 0;
    for (const Demuxer& demuxer : kDemuxers) {
        if (has_element(api, demuxer.element)) {
            mask |= format_bit(demuxer.format);
        }
    }
    GList* const decoders = api.gst_element_factory_list_get_elements(
        GST_ELEMENT_FACTORY_TYPE_DECODER, GST_RANK_MARGINAL);
    for (const Codec& codec : kCodecs) {
        GstCaps* const caps = api.gst_caps_from_string(codec.caps);
        GList* const found =
            api.gst_element_factory_list_filter(decoders, caps, GST_PAD_SINK, FALSE);
        if (found != nullptr) {
            mask |= format_bit(codec.format);
        }
        api.gst_plugin_feature_list_free(found);
        api.gst_mini_object_unref(reinterpret_cast<GstMiniObject*>(caps));
    }
    api.gst_plugin_feature_list_free(decoders);
    return mask;
}

} // namespace

const GstApi* initialized_gst() noexcept {
    static std::once_flag once;
    static const GstApi* ready = nullptr;
    std::call_once(once, [] {
        const GstApi* const api = gst_api();
        FormatMask formats = 0;
        if (api != nullptr) {
            GError* error = nullptr;
            if (api->gst_init_check(nullptr, nullptr, &error) != FALSE) {
                ready = api;
                formats = probe(*api);
            }
            if (error != nullptr) {
                api->g_error_free(error);
            }
        }
        g_formats.store(formats, std::memory_order_release);
    });
    return ready;
}

std::optional<FormatMask> installed_formats() noexcept {
    const std::uint64_t formats = g_formats.load(std::memory_order_acquire);
    if (formats == kUnknown) {
        return std::nullopt;
    }
    return static_cast<FormatMask>(formats);
}

} // namespace tessera::platform::gstreamer
