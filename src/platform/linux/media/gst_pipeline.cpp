// SPDX-License-Identifier: MIT

#include "gst_pipeline.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string_view>
#include <utility>

namespace tessera::platform::gstreamer {
namespace {

using ui::media::MediaError;
using ui::media::MediaErrorCode;

[[nodiscard]] MediaErrorCode error_code(const GstApi& api, const GError& error) noexcept {
    if (error.domain == api.gst_resource_error_quark()) {
        switch (error.code) {
        case GST_RESOURCE_ERROR_NOT_FOUND:
            return MediaErrorCode::SourceNotFound;
        case GST_RESOURCE_ERROR_OPEN_READ:
        case GST_RESOURCE_ERROR_NOT_AUTHORIZED:
            return MediaErrorCode::PermissionDenied;
        default:
            break;
        }
    } else if (error.domain == api.gst_stream_error_quark()) {
        switch (error.code) {
        case GST_STREAM_ERROR_CODEC_NOT_FOUND:
        case GST_STREAM_ERROR_TYPE_NOT_FOUND:
        case GST_STREAM_ERROR_WRONG_TYPE:
        case GST_STREAM_ERROR_NOT_IMPLEMENTED:
            return MediaErrorCode::UnsupportedFormat;
        default:
            break;
        }
    } else if (error.domain == api.gst_core_error_quark() &&
               error.code == GST_CORE_ERROR_MISSING_PLUGIN) {
        return MediaErrorCode::UnsupportedFormat;
    }
    return MediaErrorCode::DecodeFailed;
}

} // namespace

std::expected<std::unique_ptr<Pipeline>, MediaError>
Pipeline::open(const GstApi& api, Session& session, PipelineConfig config) {
    std::unique_ptr<Pipeline> pipeline(new Pipeline(api, session, std::move(config)));
    if (!pipeline->build()) {
        return std::unexpected(MediaError{MediaErrorCode::UnsupportedFormat,
                                          "GStreamer lacks a base element (the base plugins)"});
    }
    GstBus* const bus = api.gst_element_get_bus(pipeline->pipeline_);
    api.gst_bus_set_sync_handler(
        bus,
        [](GstBus*, GstMessage* message, gpointer self) {
            static_cast<Pipeline*>(self)->on_message(message);
            return GST_BUS_DROP; // nobody reads the bus, so the message ends here
        },
        pipeline.get(), nullptr);
    api.gst_object_unref(bus);
    if (api.gst_element_set_state(pipeline->pipeline_, GST_STATE_PAUSED) ==
        GST_STATE_CHANGE_FAILURE) {
        // The bus usually said why.
        return std::unexpected(pipeline->error().value_or(
            MediaError{MediaErrorCode::DecodeFailed, "GStreamer could not start the pipeline"}));
    }
    return pipeline;
}

Pipeline::~Pipeline() {
    if (pipeline_ != nullptr) {
        // Joins the streaming threads, so no callback runs after this line.
        (void)api_.gst_element_set_state(pipeline_, GST_STATE_NULL);
        api_.gst_object_unref(pipeline_);
    }
}

void Pipeline::on_message(GstMessage* message) {
    switch (GST_MESSAGE_TYPE(message)) {
    case GST_MESSAGE_ERROR: {
        GError* error = nullptr;
        api_.gst_message_parse_error(message, &error, nullptr);
        if (error != nullptr) {
            const std::lock_guard lock(mutex_);
            if (!error_) {
                error_ = MediaError{error_code(api_, *error),
                                    std::format("GStreamer: {}", error->message)};
            }
            api_.g_error_free(error);
        }
        session_.poke();
        break;
    }
    case GST_MESSAGE_ASYNC_DONE:
        if (GST_MESSAGE_SRC(message) == reinterpret_cast<GstObject*>(pipeline_)) {
            {
                const std::lock_guard lock(mutex_);
                prerolled_ = true;
            }
            session_.poke();
        }
        break;
    case GST_MESSAGE_TAG: {
        GstTagList* tags = nullptr;
        api_.gst_message_parse_tag(message, &tags);
        gchar* orientation = nullptr;
        if (tags != nullptr &&
            api_.gst_tag_list_get_string(tags, GST_TAG_IMAGE_ORIENTATION, &orientation) != FALSE) {
            const std::string_view value = orientation;
            const std::lock_guard lock(mutex_);
            orientation_turns_ = value.ends_with("-90") ? 1 : value.ends_with("-270") ? 3 : 0;
        }
        (api_.g_free)(orientation); // parenthesised: GLib also has a `g_free` macro
        if (tags != nullptr) {
            api_.gst_mini_object_unref(reinterpret_cast<GstMiniObject*>(tags));
        }
        break;
    }
    default:
        break;
    }
    api_.gst_mini_object_unref(reinterpret_cast<GstMiniObject*>(message));
}

bool Pipeline::prerolled() const {
    const std::lock_guard lock(mutex_);
    return prerolled_;
}

std::optional<MediaError> Pipeline::error() const {
    if (config_.network != nullptr) {
        if (std::optional<MediaError> network = config_.network->error()) {
            return network; // the cause of whatever the demuxer then complained about
        }
    }
    const std::lock_guard lock(mutex_);
    return error_;
}

GstCaps* Pipeline::caps_of(GstElement* sink) const {
    if (sink == nullptr) {
        return nullptr;
    }
    GstPad* const pad = api_.gst_element_get_static_pad(sink, "sink");
    if (pad == nullptr) {
        return nullptr;
    }
    GstCaps* const caps = api_.gst_pad_get_current_caps(pad);
    api_.gst_object_unref(pad);
    return caps;
}

std::optional<PictureFormat> Pipeline::picture_format() const {
    GstElement* sink = nullptr;
    int turns = 0;
    {
        const std::lock_guard lock(mutex_);
        sink = video_;
        turns = orientation_turns_;
    }
    GstCaps* const caps = caps_of(sink);
    if (caps == nullptr) {
        return std::nullopt;
    }
    const GstStructure* const structure = api_.gst_caps_get_structure(caps, 0);
    PictureFormat format;
    (void)api_.gst_structure_get_int(structure, "width", &format.width);
    (void)api_.gst_structure_get_int(structure, "height", &format.height);
    int numerator = 0;
    int denominator = 0;
    if (api_.gst_structure_get_fraction(structure, "framerate", &numerator, &denominator) !=
            FALSE &&
        numerator > 0) {
        format.frame_duration = static_cast<double>(denominator) / numerator;
    }
    api_.gst_mini_object_unref(reinterpret_cast<GstMiniObject*>(caps));
    // A decoding pipeline has turned the pictures already; the header has not.
    if (!config_.decode && turns != 0) {
        std::swap(format.width, format.height);
    }
    return format;
}

std::optional<hal::AudioFormat> Pipeline::audio_format() const {
    GstElement* sink = nullptr;
    {
        const std::lock_guard lock(mutex_);
        sink = audio_;
    }
    GstCaps* const caps = caps_of(sink);
    if (caps == nullptr) {
        return std::nullopt;
    }
    const GstStructure* const structure = api_.gst_caps_get_structure(caps, 0);
    int rate = 0;
    int channels = 0;
    (void)api_.gst_structure_get_int(structure, "rate", &rate);
    (void)api_.gst_structure_get_int(structure, "channels", &channels);
    api_.gst_mini_object_unref(reinterpret_cast<GstMiniObject*>(caps));
    hal::AudioFormat format;
    format.sample_rate = static_cast<std::uint32_t>(std::max(rate, 0));
    // A compressed header can name more channels than a device takes; the decoder is asked for
    // no more than that.
    format.channels = static_cast<std::uint32_t>(
        std::clamp(channels, 0, static_cast<int>(hal::kMaxAudioChannels)));
    return hal::valid_audio_format(format) ? std::optional(format) : std::nullopt;
}

double Pipeline::duration() const {
    gint64 nanoseconds = 0;
    if (api_.gst_element_query_duration(pipeline_, GST_FORMAT_TIME, &nanoseconds) == FALSE ||
        nanoseconds < 0) {
        return 0.0;
    }
    return static_cast<double>(nanoseconds) / GST_SECOND;
}

void Pipeline::play() {
    (void)api_.gst_element_set_state(pipeline_, GST_STATE_PLAYING);
}

bool Pipeline::seek(double position) {
    return api_.gst_element_seek_simple(
               pipeline_, GST_FORMAT_TIME,
               static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
               static_cast<gint64>(std::llround(std::max(0.0, position) * GST_SECOND))) != FALSE;
}

GstAppSink* Pipeline::video_sink() const {
    const std::lock_guard lock(mutex_);
    return config_.decode ? reinterpret_cast<GstAppSink*>(video_) : nullptr;
}

GstAppSink* Pipeline::audio_sink() const {
    const std::lock_guard lock(mutex_);
    return config_.decode ? reinterpret_cast<GstAppSink*>(audio_) : nullptr;
}

} // namespace tessera::platform::gstreamer
