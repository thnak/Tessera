// SPDX-License-Identifier: MIT

#include "window_title_x11.hpp"

#include <string>

namespace tessera::hal::detail {

void x11_set_title(Display* display, ::Window window, std::thread::id owner,
                   std::string_view title) {
    if (display == nullptr || window == 0 || std::this_thread::get_id() != owner) {
        return;
    }
    const std::string text(title);
    XStoreName(display, window, text.c_str());
    const Atom net_wm_name = XInternAtom(display, "_NET_WM_NAME", False);
    const Atom utf8_string = XInternAtom(display, "UTF8_STRING", False);
    if (net_wm_name != None && utf8_string != None) {
        XChangeProperty(display, window, net_wm_name, utf8_string, 8, PropModeReplace,
                        reinterpret_cast<const unsigned char*>(text.data()),
                        static_cast<int>(text.size()));
    }
    XFlush(display);
}

} // namespace tessera::hal::detail
