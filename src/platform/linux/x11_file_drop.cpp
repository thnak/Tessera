// SPDX-License-Identifier: MIT

#include "x11_file_drop.hpp"
// clang-format off
#include "x11_error_trap.hpp"
// clang-format on
#include "tessera/hal/timer/steady_time.hpp"

#include <X11/Xatom.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>

namespace tessera::hal::detail {
namespace {

constexpr long kXdndVersion = 5;
constexpr unsigned long kMaxTypes = 256;

} // namespace

void X11FileDrop::attach(Display* display, ::Window window, ::Window root) {
    display_ = display;
    window_ = window;
    root_ = root;
    const auto atom = [display](const char* name) { return XInternAtom(display, name, False); };
    atoms_ = {atom("XdndAware"),        atom("XdndEnter"),      atom("XdndPosition"),
              atom("XdndStatus"),       atom("XdndLeave"),      atom("XdndDrop"),
              atom("XdndFinished"),     atom("XdndSelection"),  atom("XdndTypeList"),
              atom("text/uri-list"),    atom("XdndActionCopy"), atom("INCR"),
              atom("TESSERA_XDND_DATA")};
}

void X11FileDrop::set_enabled(bool enabled) {
    if (display_ == nullptr || enabled == enabled_) {
        return;
    }
    enabled_ = enabled;
    if (enabled) {
        const long version = kXdndVersion;
        XChangeProperty(display_, window_, atoms_.aware, XA_ATOM, 32, PropModeReplace,
                        reinterpret_cast<const unsigned char*>(&version), 1);
    } else {
        XDeleteProperty(display_, window_, atoms_.aware);
        leave();
    }
    XFlush(display_);
}

bool X11FileDrop::handle(const XEvent& event, float scale) {
    if (display_ == nullptr) {
        return false;
    }
    if (event.type == SelectionNotify) {
        if (event.xselection.selection != atoms_.selection) {
            return false;
        }
        on_selection(event.xselection);
        return true;
    }
    if (event.type != ClientMessage || event.xclient.format != 32) {
        return false;
    }
    const XClientMessageEvent& message = event.xclient;
    const Atom type = message.message_type;
    if (type == atoms_.enter) {
        on_enter(message);
        return true;
    }
    if (type != atoms_.position && type != atoms_.leave && type != atoms_.drop) {
        return false;
    }
    if (static_cast<::Window>(message.data.l[0]) != source_ || source_ == 0) {
        return true; // a message of a drag this window never entered
    }
    if (type == atoms_.position) {
        on_position(message, scale);
    } else if (type == atoms_.drop) {
        on_drop(message);
    } else {
        leave();
    }
    return true;
}

bool X11FileDrop::offers_uri_list(const XClientMessageEvent& message) const {
    if ((message.data.l[1] & 1) == 0) {
        for (int i = 2; i < 5; ++i) {
            if (static_cast<Atom>(message.data.l[i]) == atoms_.uri_list) {
                return true;
            }
        }
        return false;
    }
    // More than three types: they are listed on the source window.
    Atom type = 0;
    int format = 0;
    unsigned long count = 0;
    unsigned long remaining = 0;
    unsigned char* data = nullptr;
    bool found = false;
    X11ErrorTrap trap(display_);
    if (XGetWindowProperty(display_, source_, atoms_.type_list, 0, kMaxTypes, False, XA_ATOM, &type,
                           &format, &count, &remaining, &data) == Success &&
        data != nullptr && type == XA_ATOM && format == 32) {
        // Xlib hands 32-bit items back as `long`.
        const auto* types = reinterpret_cast<const Atom*>(data);
        found = std::find(types, types + count, atoms_.uri_list) != types + count;
    }
    if (data != nullptr) {
        XFree(data);
    }
    return found;
}

void X11FileDrop::on_enter(const XClientMessageEvent& message) {
    leave(); // a source that never said goodbye
    if (!enabled_ || (message.data.l[1] >> 24 & 0xFF) < 3) {
        return;
    }
    source_ = static_cast<::Window>(message.data.l[0]);
    uri_list_ = offers_uri_list(message);
}

void X11FileDrop::on_position(const XClientMessageEvent& message, float scale) {
    // The root coordinates, two signed 16-bit halves.
    const auto packed = static_cast<std::uint32_t>(message.data.l[2]);
    const int root_x = static_cast<std::int16_t>(packed >> 16);
    const int root_y = static_cast<std::int16_t>(packed & 0xFFFFU);
    int local_x = 0;
    int local_y = 0;
    ::Window child = 0;
    XTranslateCoordinates(display_, root_, window_, root_x, root_y, &local_x, &local_y, &child);
    const float divisor = scale > 0.0F ? scale : 1.0F;
    x_ = static_cast<float>(local_x) / divisor;
    y_ = static_cast<float>(local_y) / divisor;
    if (uri_list_) {
        over_ = true;
        push(ui::InputEventType::FileDragMove);
    }
    // Bit 0 accepts, bit 1 asks for further positions everywhere (the rectangle stays empty).
    send(atoms_.status, uri_list_ ? 3 : 2, 0, 0,
         uri_list_ ? static_cast<long>(atoms_.action_copy) : 0);
}

void X11FileDrop::on_drop(const XClientMessageEvent& message) {
    if (!uri_list_) {
        finish(false);
        return;
    }
    dropping_ = true;
    XConvertSelection(display_, atoms_.selection, atoms_.uri_list, atoms_.transfer, window_,
                      static_cast<Time>(message.data.l[2]));
    XFlush(display_);
}

void X11FileDrop::on_selection(const XSelectionEvent& event) {
    if (!dropping_) {
        return;
    }
    dropping_ = false;
    if (event.property != atoms_.transfer) {
        finish(false); // the source refused or went away
        return;
    }
    Atom type = 0;
    int format = 0;
    unsigned long count = 0;
    unsigned long remaining = 0;
    unsigned char* data = nullptr;
    constexpr long kWords = static_cast<long>(ui::kMaxUriListBytes / 4) + 1;
    const int status =
        XGetWindowProperty(display_, window_, atoms_.transfer, 0, kWords, True, AnyPropertyType,
                           &type, &format, &count, &remaining, &data);
    ui::FileList files;
    if (status == Success && data != nullptr && format == 8 && remaining == 0) {
        files = ui::parse_uri_list(std::string_view(reinterpret_cast<const char*>(data), count));
    } else if (status == Success && (type == atoms_.incr || remaining > 0)) {
        files.rejected = 1; // longer than the bound: not read in pieces
    }
    if (data != nullptr) {
        XFree(data);
    }
    if (status == Success && remaining > 0) {
        XDeleteProperty(display_, window_, atoms_.transfer); // `delete` only fires once all is read
    }
    if (files.empty() || queue_ == nullptr) {
        finish(false);
        return;
    }
    const bool accepted = !files.paths.empty();
    over_ = false; // the drop ends the engine's file drag by itself
    push(ui::InputEventType::FileDrop, queue_->stage_files(std::move(files)));
    finish(accepted);
}

void X11FileDrop::send(Atom type, long flags, long data2, long data3, long data4) const {
    XEvent event{};
    event.xclient.type = ClientMessage;
    event.xclient.display = display_;
    event.xclient.window = source_;
    event.xclient.message_type = type;
    event.xclient.format = 32;
    event.xclient.data.l[0] = static_cast<long>(window_);
    event.xclient.data.l[1] = flags;
    event.xclient.data.l[2] = data2;
    event.xclient.data.l[3] = data3;
    event.xclient.data.l[4] = data4;
    X11ErrorTrap trap(display_); // the source window may be gone
    XSendEvent(display_, source_, False, NoEventMask, &event);
}

void X11FileDrop::finish(bool accepted) {
    if (source_ != 0) {
        send(atoms_.finished, accepted ? 1 : 0,
             accepted ? static_cast<long>(atoms_.action_copy) : 0, 0, 0);
    }
    leave();
}

void X11FileDrop::leave() {
    if (over_) {
        push(ui::InputEventType::FileDragLeave);
    }
    over_ = false;
    dropping_ = false;
    uri_list_ = false;
    source_ = 0;
}

void X11FileDrop::push(ui::InputEventType type, std::uint32_t files_token) const {
    if (queue_ == nullptr) {
        return;
    }
    ui::InputEvent event;
    event.type = type;
    event.x = x_;
    event.y = y_;
    event.device_id = files_token;
    event.timestamp_s = steady_now_seconds();
    // A full queue sets its overflow flag; the application reports it.
    (void)queue_->push(event);
}

} // namespace tessera::hal::detail
