// SPDX-License-Identifier: MIT

#include "gst_api.hpp"

#include <dlfcn.h>

namespace tessera::platform::gstreamer {
namespace {

template<typename Function>
[[nodiscard]] bool symbol(void* library, const char* name, Function& out) noexcept {
    out = reinterpret_cast<Function>(::dlsym(library, name));
    return out != nullptr;
}

[[nodiscard]] void* open_library(const char* name) noexcept {
    return ::dlopen(name, RTLD_NOW | RTLD_LOCAL);
}

} // namespace

bool load_gst_api(GstApi& api, const GstLibraryNames& names) {
    void* const glib = open_library(names.glib);
    void* const gobject = open_library(names.gobject);
    void* const core = open_library(names.gstreamer);
    void* const app = open_library(names.app);
    if (glib == nullptr || gobject == nullptr || core == nullptr || app == nullptr) {
        return false;
    }
    bool complete = true;
#define TESSERA_GST_LOAD(library, name) complete = symbol(library, #name, api.name) && complete;
#define TESSERA_GLIB_LOAD(name) TESSERA_GST_LOAD(glib, name)
#define TESSERA_GOBJECT_LOAD(name) TESSERA_GST_LOAD(gobject, name)
#define TESSERA_CORE_LOAD(name) TESSERA_GST_LOAD(core, name)
#define TESSERA_APP_LOAD(name) TESSERA_GST_LOAD(app, name)
    TESSERA_GLIB_SYMBOLS(TESSERA_GLIB_LOAD)
    TESSERA_GOBJECT_SYMBOLS(TESSERA_GOBJECT_LOAD)
    TESSERA_GSTREAMER_SYMBOLS(TESSERA_CORE_LOAD)
    TESSERA_GSTAPP_SYMBOLS(TESSERA_APP_LOAD)
#undef TESSERA_APP_LOAD
#undef TESSERA_CORE_LOAD
#undef TESSERA_GOBJECT_LOAD
#undef TESSERA_GLIB_LOAD
#undef TESSERA_GST_LOAD
    return complete;
}

const GstApi* gst_api() noexcept {
    static const struct Loaded {
        GstApi api;
        bool ok;
        Loaded() noexcept
            : ok(load_gst_api(api, {})) {}
    } loaded;
    return loaded.ok ? &loaded.api : nullptr;
}

} // namespace tessera::platform::gstreamer
