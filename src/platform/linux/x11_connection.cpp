// SPDX-License-Identifier: MIT

#include "tessera/hal/window.hpp"
#include "tessera/ui/input.hpp"
#include "x11_connection.hpp"
#include "x11_display.hpp"
#include "x11_input.hpp"

#include <cstddef>
#include <iterator>

namespace tessera::hal::detail {

X11Connection::X11Connection() {
    display_ = XOpenDisplay(nullptr);
    if (display_ == nullptr) {
        return;
    }
    screen_ = DefaultScreen(display_);
    root_ = RootWindow(display_, screen_);
    dpi_ = query_x11_xft_dpi(display_);
}

X11Connection::~X11Connection() {
    if (display_ != nullptr) {
        XCloseDisplay(display_);
        display_ = nullptr;
    }
}

int X11Connection::file_descriptor() const noexcept {
    return display_ != nullptr ? ConnectionNumber(display_) : -1;
}

void X11Connection::add_peer(X11Peer* peer) noexcept {
    if (peer == nullptr) {
        return;
    }
    for (std::size_t index = 0; index < peer_count_; ++index) {
        if (peers_[index] == peer) {
            return;
        }
    }
    if (peer_count_ < std::size(peers_)) {
        peers_[peer_count_++] = peer;
    }
}

void X11Connection::remove_peer(X11Peer* peer) noexcept {
    for (std::size_t index = 0; index < peer_count_; ++index) {
        if (peers_[index] != peer) {
            continue;
        }
        for (std::size_t move = index; move + 1 < peer_count_; ++move) {
            peers_[move] = peers_[move + 1];
        }
        --peer_count_;
        peers_[peer_count_] = nullptr;
        return;
    }
}

X11Peer* X11Connection::peer_for(::Window window) const noexcept {
    for (std::size_t index = 0; index < peer_count_; ++index) {
        if (peers_[index] != nullptr && peers_[index]->x11_window_id() == window) {
            return peers_[index];
        }
    }
    return nullptr;
}

void X11Connection::pump_events() {
    if (display_ == nullptr) {
        return;
    }
    while (XPending(display_) > 0) {
        XEvent event{};
        XNextEvent(display_, &event);
        // A GenericEvent (XI2) has no XAnyEvent window field in Xlib's union, so it is
        // broadcast and the XI2 pump filters it by the device event's target window.
        X11Peer* target = event.type == GenericEvent ? nullptr : peer_for(event.xany.window);
        // The application's raw filter sees the event first (issue #1849); a consumed event never
        // reaches the process observer or a window peer.
        if (raw_filter_consumes(event, target)) {
            continue;
        }
        if (process_observer_ != nullptr) {
            process_observer_->x11_process_event(event);
        }
        bool filtered = false;
        if (target != nullptr) {
            filtered = target->x11_filter_event(event);
        } else if (peer_count_ > 0) {
            filtered = peers_[0]->x11_filter_event(event);
        }
        if (filtered && event.type != KeyPress && event.type != KeyRelease) {
            continue;
        }
        bool auto_repeat = false;
        if (event.type == KeyRelease && XPending(display_) > 0) {
            XEvent next{};
            XPeekEvent(display_, &next);
            if (next.type == KeyPress &&
                X11InputTranslator::is_auto_repeat_pair(event.xkey, next.xkey)) {
                XNextEvent(display_, &event);
                auto_repeat = true;
                target = peer_for(event.xany.window);
            }
        }
        if (event.type == GenericEvent || event.xany.window == root_ ||
            event.type == MappingNotify) {
            // Root/display notifications belong to the process, so every live window sees one.
            const std::size_t count = peer_count_;
            for (std::size_t index = 0; index < count; ++index) {
                if (index < peer_count_ && peers_[index] != nullptr) {
                    XEvent copy = event;
                    peers_[index]->x11_handle_event(copy, auto_repeat, filtered);
                }
            }
            continue;
        }
        if (target != nullptr) {
            target->x11_handle_event(event, auto_repeat, filtered);
        }
    }
}

bool X11Connection::raw_filter_consumes(XEvent& event, X11Peer* target) const {
    if (target != nullptr) {
        return target->x11_raw_filter(event);
    }
    // A root/display notification is broadcast to every live peer, so any peer's filter may
    // consume it; one consume suppresses the whole broadcast.
    for (std::size_t index = 0; index < peer_count_; ++index) {
        if (peers_[index] != nullptr && peers_[index]->x11_raw_filter(event)) {
            return true;
        }
    }
    return false;
}

bool X11Connection::has_pending_events() const {
    if (display_ != nullptr && XPending(display_) > 0) {
        return true;
    }
    for (std::size_t index = 0; index < peer_count_; ++index) {
        if (peers_[index] != nullptr && peers_[index]->x11_has_pending_events()) {
            return true;
        }
    }
    return false;
}

std::size_t X11Connection::displays(std::span<DisplayInfo> out) const noexcept {
    if (display_ == nullptr) {
        return 0;
    }
    return query_x11_displays(display_, root_, out);
}

} // namespace tessera::hal::detail
