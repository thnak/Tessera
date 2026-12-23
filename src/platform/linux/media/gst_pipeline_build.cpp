// SPDX-License-Identifier: MIT
//
// Building half of `Pipeline`: the elements, and the branch behind each stream `decodebin` finds.

#include "gst_pipeline.hpp"

#include <format>
#include <string_view>

namespace tessera::platform::gstreamer {
namespace {

// `GstAutoplugSelectResult`, which no public header declares.
constexpr int kTry = 0;
constexpr int kExpose = 1;
constexpr int kSkip = 2;
// `GstVideoOrientationMethod`: follow the stream's orientation tag.
constexpr int kVideoDirectionAuto = 8;

} // namespace

GstElement* Pipeline::add(const char* factory) {
    GstElement* const element = api_.gst_element_factory_make(factory, nullptr);
    if (element != nullptr) {
        (void)api_.gst_bin_add(reinterpret_cast<GstBin*>(pipeline_), element); // takes it
    }
    return element;
}

bool Pipeline::build() {
    pipeline_ = api_.gst_pipeline_new(nullptr);
    if (pipeline_ == nullptr) {
        return false;
    }
    GstElement* const source = add(config_.network != nullptr ? "appsrc" : "filesrc");
    decodebin_ = add("decodebin");
    if (source == nullptr || decodebin_ == nullptr ||
        api_.gst_element_link(source, decodebin_) == FALSE) {
        return false;
    }
    if (config_.network != nullptr) {
        config_.network->connect(api_, reinterpret_cast<GstAppSrc*>(source));
    } else {
        api_.g_object_set(source, "location", config_.path.c_str(), nullptr);
    }

    const auto added = +[](GstElement*, GstPad* pad, gpointer self) {
        static_cast<Pipeline*>(self)->pad_added(pad);
    };
    const auto select =
        +[](GstElement*, GstPad*, GstCaps*, GstElementFactory* factory, gpointer self) -> int {
        return static_cast<Pipeline*>(self)->autoplug(factory);
    };
    (void)api_.g_signal_connect_data(decodebin_, "pad-added", reinterpret_cast<GCallback>(added),
                                     this, nullptr, GConnectFlags{});
    (void)api_.g_signal_connect_data(decodebin_, "autoplug-select",
                                     reinterpret_cast<GCallback>(select), this, nullptr,
                                     GConnectFlags{});
    return true;
}

int Pipeline::autoplug(GstElementFactory* factory) const {
    const gchar* const metadata =
        api_.gst_element_factory_get_metadata(factory, GST_ELEMENT_METADATA_KLASS);
    const std::string_view klass = metadata != nullptr ? metadata : "";
    // HLS, DASH and RTSP/SDP demuxers fetch with GStreamer's own network stack, past the app's
    // rules; streaming is the streaming engine's work (ADR-138 section 5).
    if (klass.find("Adaptive") != std::string_view::npos ||
        klass.find("Network") != std::string_view::npos) {
        return kSkip;
    }
    const bool decoder = klass.find("Decoder") != std::string_view::npos;
    const bool picture = klass.find("Video") != std::string_view::npos ||
                         klass.find("Image") != std::string_view::npos;
    // `preload="metadata"` reads the header only, and an `AudioPlayer` decodes no pictures.
    if (decoder && (!config_.decode || (picture && !config_.wants_video))) {
        return kExpose;
    }
    return kTry;
}

GstElement* Pipeline::decoded_branch(Kind kind) {
    const bool video = kind == Kind::Video;
    GstElement* const queue = add("queue");
    GstElement* const convert = add(video ? "videoconvert" : "audioconvert");
    // Video: turn a phone's picture upright, where the "good" plugins are installed. Audio:
    // resample to what the player was told.
    GstElement* middle = add(video ? "videoflip" : "audioresample");
    GstElement* const sink = add("appsink");
    if (queue == nullptr || convert == nullptr || sink == nullptr ||
        (!video && middle == nullptr)) {
        return nullptr;
    }
    if (video && middle != nullptr) {
        api_.g_object_set(middle, "video-direction", kVideoDirectionAuto, nullptr);
    }
    const std::string caps =
        video ? std::string("video/x-raw, format=(string)RGBA")
        : config_.audio
            ? std::format("audio/x-raw, format=(string)F32LE, layout=(string)interleaved, "
                          "rate=(int){}, channels=(int){}",
                          config_.audio->sample_rate, config_.audio->channels)
            : std::format("audio/x-raw, format=(string)F32LE, layout=(string)interleaved, "
                          "rate=(int)[{}, {}], channels=(int)[1, {}]",
                          hal::kMinAudioSampleRate, hal::kMaxAudioSampleRate,
                          hal::kMaxAudioChannels);
    auto* const appsink = reinterpret_cast<GstAppSink*>(sink);
    GstCaps* const accepted = api_.gst_caps_from_string(caps.c_str());
    api_.gst_app_sink_set_caps(appsink, accepted);
    api_.gst_mini_object_unref(reinterpret_cast<GstMiniObject*>(accepted));
    // One sample waits here; the queue in front holds what was decoded ahead.
    api_.gst_app_sink_set_max_buffers(appsink, 1);
    api_.g_object_set(sink, "sync", FALSE, nullptr);
    GstAppSinkCallbacks callbacks{};
    callbacks.new_sample = [](GstAppSink*, gpointer session) {
        static_cast<Session*>(session)->poke();
        return GST_FLOW_OK;
    };
    callbacks.eos = [](GstAppSink*, gpointer session) { static_cast<Session*>(session)->poke(); };
    api_.gst_app_sink_set_callbacks(appsink, &callbacks, &session_, nullptr);

    const bool linked = api_.gst_element_link(queue, convert) != FALSE &&
                        (middle != nullptr ? api_.gst_element_link(convert, middle) != FALSE &&
                                                 api_.gst_element_link(middle, sink) != FALSE
                                           : api_.gst_element_link(convert, sink) != FALSE);
    if (!linked) {
        return nullptr;
    }
    for (GstElement* const element : {sink, middle, convert, queue}) {
        if (element != nullptr) {
            (void)api_.gst_element_sync_state_with_parent(element);
        }
    }
    const std::lock_guard lock(mutex_);
    (video ? video_ : audio_) = sink;
    return queue;
}

void Pipeline::pad_added(GstPad* pad) {
    GstCaps* caps = api_.gst_pad_get_current_caps(pad);
    if (caps == nullptr) {
        caps = api_.gst_pad_query_caps(pad, nullptr);
    }
    if (caps == nullptr) {
        return;
    }
    const std::string_view name = api_.gst_structure_get_name(api_.gst_caps_get_structure(caps, 0));
    const bool video = name.starts_with("video/") || name.starts_with("image/");
    const bool audio = name.starts_with("audio/");
    api_.gst_mini_object_unref(reinterpret_cast<GstMiniObject*>(caps));

    bool first = false;
    {
        const std::lock_guard lock(mutex_);
        first = video ? video_ == nullptr : audio && audio_ == nullptr;
    }
    GstElement* head = nullptr;
    if (first && config_.decode && (audio || config_.wants_video)) {
        head = decoded_branch(video ? Kind::Video : Kind::Audio);
    } else {
        // Another track, subtitles, or a metadata pipeline: swallow it, or the demuxer stops.
        head = add("fakesink");
        if (head != nullptr) {
            // Only the sink a metadata pipeline reads holds the preroll back; a sparse track
            // would hold it for ever.
            const gboolean waits = first && !config_.decode ? TRUE : FALSE;
            api_.g_object_set(head, "sync", FALSE, "async", waits, nullptr);
            (void)api_.gst_element_sync_state_with_parent(head);
            const std::lock_guard lock(mutex_);
            if (first && !config_.decode) {
                (video ? video_ : audio_) = head;
            }
        }
    }
    if (head == nullptr) {
        return;
    }
    GstPad* const input = api_.gst_element_get_static_pad(head, "sink");
    if (input != nullptr) {
        if (api_.gst_pad_is_linked(input) == FALSE) {
            (void)api_.gst_pad_link(pad, input);
        }
        api_.gst_object_unref(input);
    }
}

} // namespace tessera::platform::gstreamer
