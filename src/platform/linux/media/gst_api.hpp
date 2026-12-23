// SPDX-License-Identifier: MIT
//
// GStreamer loaded at run time (issue #1303, ADR-138 section 3): LGPL libraries the user installed
// are never linked and never shipped. The headers give the types and the signatures only, so
// nothing here may call one of their inline functions.

#pragma once

#include <gst/app/gstappsink.h>
#include <gst/app/gstappsrc.h>
#include <gst/gst.h>

// X(function) for every symbol, grouped by the library that exports it.
#define TESSERA_GLIB_SYMBOLS(X)                                                                    \
    X(g_error_free)                                                                                \
    X(g_free)
#define TESSERA_GOBJECT_SYMBOLS(X)                                                                 \
    X(g_object_set)                                                                                \
    X(g_signal_connect_data)
#define TESSERA_GSTREAMER_SYMBOLS(X)                                                               \
    X(gst_bin_add)                                                                                 \
    X(gst_buffer_fill)                                                                             \
    X(gst_buffer_map)                                                                              \
    X(gst_buffer_new_allocate)                                                                     \
    X(gst_buffer_unmap)                                                                            \
    X(gst_bus_set_sync_handler)                                                                    \
    X(gst_caps_from_string)                                                                        \
    X(gst_caps_get_structure)                                                                      \
    X(gst_core_error_quark)                                                                        \
    X(gst_element_factory_find)                                                                    \
    X(gst_element_factory_get_metadata)                                                            \
    X(gst_element_factory_list_filter)                                                             \
    X(gst_element_factory_list_get_elements)                                                       \
    X(gst_element_factory_make)                                                                    \
    X(gst_element_get_bus)                                                                         \
    X(gst_element_get_static_pad)                                                                  \
    X(gst_element_link)                                                                            \
    X(gst_element_query_duration)                                                                  \
    X(gst_element_seek_simple)                                                                     \
    X(gst_element_set_state)                                                                       \
    X(gst_element_sync_state_with_parent)                                                          \
    X(gst_init_check)                                                                              \
    X(gst_message_parse_error)                                                                     \
    X(gst_message_parse_tag)                                                                       \
    X(gst_mini_object_unref)                                                                       \
    X(gst_object_unref)                                                                            \
    X(gst_pad_get_current_caps)                                                                    \
    X(gst_pad_is_linked)                                                                           \
    X(gst_pad_link)                                                                                \
    X(gst_pad_query_caps)                                                                          \
    X(gst_pipeline_new)                                                                            \
    X(gst_plugin_feature_list_free)                                                                \
    X(gst_resource_error_quark)                                                                    \
    X(gst_sample_get_buffer)                                                                       \
    X(gst_sample_get_caps)                                                                         \
    X(gst_sample_get_segment)                                                                      \
    X(gst_segment_to_stream_time)                                                                  \
    X(gst_stream_error_quark)                                                                      \
    X(gst_structure_get_fraction)                                                                  \
    X(gst_structure_get_int)                                                                       \
    X(gst_structure_get_name)                                                                      \
    X(gst_tag_list_get_string)
#define TESSERA_GSTAPP_SYMBOLS(X)                                                                  \
    X(gst_app_sink_is_eos)                                                                         \
    X(gst_app_sink_set_callbacks)                                                                  \
    X(gst_app_sink_set_caps)                                                                       \
    X(gst_app_sink_set_max_buffers)                                                                \
    X(gst_app_sink_try_pull_sample)                                                                \
    X(gst_app_src_end_of_stream)                                                                   \
    X(gst_app_src_push_buffer)                                                                     \
    X(gst_app_src_set_callbacks)                                                                   \
    X(gst_app_src_set_size)                                                                        \
    X(gst_app_src_set_stream_type)

namespace tessera::platform::gstreamer {

struct GstApi {
#define TESSERA_GST_MEMBER(name) decltype(&::name) name = nullptr;
    TESSERA_GLIB_SYMBOLS(TESSERA_GST_MEMBER)
    TESSERA_GOBJECT_SYMBOLS(TESSERA_GST_MEMBER)
    TESSERA_GSTREAMER_SYMBOLS(TESSERA_GST_MEMBER)
    TESSERA_GSTAPP_SYMBOLS(TESSERA_GST_MEMBER)
#undef TESSERA_GST_MEMBER
};

struct GstLibraryNames {
    const char* glib = "libglib-2.0.so.0";
    const char* gobject = "libgobject-2.0.so.0";
    const char* gstreamer = "libgstreamer-1.0.so.0";
    const char* app = "libgstapp-1.0.so.0";
};

// False when a library or a symbol is missing. The libraries stay loaded: GLib cannot be unloaded.
[[nodiscard]] bool load_gst_api(GstApi& api, const GstLibraryNames& names);

// The table of this process, loaded on the first call; null where GStreamer is not installed.
[[nodiscard]] const GstApi* gst_api() noexcept;

} // namespace tessera::platform::gstreamer
