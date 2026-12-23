// SPDX-License-Identifier: MIT

#include "gst_runtime.hpp"
#include "gstreamer_test_clip.hpp"

#include <dlfcn.h>
#include <filesystem>
#include <format>

namespace tessera::testing::media {
namespace {

using platform::gstreamer::GstApi;

template<typename Function> [[nodiscard]] Function core_symbol(const char* name) {
    void* const core = ::dlopen(platform::gstreamer::GstLibraryNames{}.gstreamer, RTLD_NOW);
    return core != nullptr ? reinterpret_cast<Function>(::dlsym(core, name)) : nullptr;
}

} // namespace

bool write_gstreamer_clip(const std::string& path, const std::string& tags) {
    const GstApi* const api = platform::gstreamer::initialized_gst();
    if (api == nullptr) {
        return false;
    }
    const auto launch = core_symbol<decltype(&::gst_parse_launch)>("gst_parse_launch");
    const auto pop =
        core_symbol<decltype(&::gst_bus_timed_pop_filtered)>("gst_bus_timed_pop_filtered");
    if (launch == nullptr || pop == nullptr) {
        return false;
    }
    const std::string inject =
        tags.empty() ? std::string{} : std::format("taginject tags=\"{}\" ! ", tags);
    const std::string description = std::format(
        "videotestsrc num-buffers=30 pattern=red ! video/x-raw,width=64,height=48,framerate=30/1 ! "
        "{}jpegenc ! qtmux name=mux ! filesink name=out location={} "
        "audiotestsrc num-buffers=30 samplesperbuffer=1600 ! "
        "audio/x-raw,format=S16LE,rate=48000,channels=2 ! mux.",
        inject, path);
    GError* error = nullptr;
    GstElement* const pipeline = launch(description.c_str(), &error);
    bool written = pipeline != nullptr && error == nullptr;
    if (error != nullptr) {
        api->g_error_free(error);
    }
    if (written) {
        (void)api->gst_element_set_state(pipeline, GST_STATE_PLAYING);
        GstBus* const bus = api->gst_element_get_bus(pipeline);
        GstMessage* const done = pop(
            bus, 20 * GST_SECOND, static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
        written = done != nullptr && GST_MESSAGE_TYPE(done) == GST_MESSAGE_EOS;
        if (done != nullptr) {
            api->gst_mini_object_unref(reinterpret_cast<GstMiniObject*>(done));
        }
        api->gst_object_unref(bus);
    }
    if (pipeline != nullptr) {
        (void)api->gst_element_set_state(pipeline, GST_STATE_NULL);
        api->gst_object_unref(pipeline);
    }
    return written && std::filesystem::exists(path);
}

} // namespace tessera::testing::media
