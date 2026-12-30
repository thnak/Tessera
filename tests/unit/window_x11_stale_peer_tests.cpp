// SPDX-License-Identifier: MIT
//
// Another client's window, named to us by a property, may no longer exist. EWMH leaves
// `_NET_SUPPORTING_WM_CHECK` on the root after a window manager dies, and reading the name of the
// window it points at is then a BadWindow, which Xlib's default handler answers by ending the
// process. Creating a window must survive it. Skips without DISPLAY.

#include "tessera/hal/platform.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/testing/err_stream.hpp"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
// X.h defines `CursorShape` as an object-like macro, which would rewrite the HAL enumerator names.
#ifdef CursorShape
#undef CursorShape
#endif

#include <cstdlib>
#include <string>

int main() {
    const char* display_name = std::getenv("DISPLAY");
    if (display_name == nullptr || display_name[0] == '\0') {
        tessera::testing::out() << "window_x11_stale_peer: skipped (DISPLAY is not set)\n";
        return 0;
    }
    setenv("TESSERA_WINDOW_BACKEND", "x11", 1);
    Display* display = XOpenDisplay(nullptr);
    if (display == nullptr) {
        tessera::testing::out() << "window_x11_stale_peer: skipped (cannot open DISPLAY)\n";
        return 0;
    }
    const int screen = DefaultScreen(display);
    const ::Window root = RootWindow(display, screen);
    const Atom check = XInternAtom(display, "_NET_SUPPORTING_WM_CHECK", False);
    (void)XInternAtom(display, "_NET_WM_NAME", False);

    // The window manager is only looked for under a compositor, so play one.
    const std::string selection = "_NET_WM_CM_S" + std::to_string(screen);
    const ::Window compositor = XCreateSimpleWindow(display, root, 0, 0, 1, 1, 0, 0, 0);
    XSetSelectionOwner(display, XInternAtom(display, selection.c_str(), False), compositor,
                       CurrentTime);
    const ::Window manager = XCreateSimpleWindow(display, root, 0, 0, 1, 1, 0, 0, 0);
    XDestroyWindow(display, manager);
    XChangeProperty(display, root, check, XA_WINDOW, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char*>(&manager), 1);
    XSync(display, False);

    bool created = false;
    {
        auto platform = tessera::hal::create_platform(tessera::hal::PlatformDesc{});
        tessera::hal::WindowDesc desc;
        desc.title = "Tessera X11 stale peer test";
        desc.visible = false;
        created = platform != nullptr && platform->create_window(desc) != nullptr;
    }

    XDeleteProperty(display, root, check);
    XCloseDisplay(display);
    if (!created) {
        tessera::testing::err() << "window_x11_stale_peer: no window\n";
        return 1;
    }
    tessera::testing::out() << "window_x11_stale_peer: ok\n";
    return 0;
}
