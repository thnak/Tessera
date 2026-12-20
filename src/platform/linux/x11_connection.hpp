// SPDX-License-Identifier: MIT

// The process's one X11 connection (ADR-142): owns the Display and routes each server event to
// the window peer that owns its X window. Windows borrow it and never open or close a Display.

#pragma once

#include "tessera/hal/display.hpp"
#include "tessera/hal/window.hpp"

#include <X11/Xlib.h>
#include <cstddef>
#include <memory>
#include <span>

namespace tessera::hal::detail {

// Implemented by each X11 window. The connection calls these on the UI thread after routing.
class X11Peer {
public:
    virtual ~X11Peer() = default;
    [[nodiscard]] virtual ::Window x11_window_id() const noexcept = 0;
    // The application's raw event filter (issue #1849), called before Tessera handles the event.
    // True when the app consumed it and Tessera must not see it. The default has no filter.
    virtual bool x11_raw_filter(XEvent& event) {
        (void)event;
        return false;
    }
    // XFilterEvent for an event directed at this window (input-method protocol messages).
    virtual bool x11_filter_event(XEvent& event) = 0;
    virtual void x11_handle_event(XEvent& event, bool auto_repeat, bool filtered) = 0;
    [[nodiscard]] virtual bool x11_has_pending_events() const = 0;
};

// Implemented by the process platform. Every event drained from the connection is offered to it
// before the window peers see it, so process-level notifications (RandR topology/mode changes)
// become SystemEvents; the observer must not mutate or consume the event.
class X11ProcessObserver {
public:
    virtual ~X11ProcessObserver() = default;
    virtual void x11_process_event(XEvent& event) = 0;
};

class X11Connection final {
public:
    X11Connection();
    ~X11Connection();

    X11Connection(const X11Connection&) = delete;
    X11Connection& operator=(const X11Connection&) = delete;

    [[nodiscard]] bool valid() const noexcept {
        return display_ != nullptr;
    }
    [[nodiscard]] Display* display() const noexcept {
        return display_;
    }
    [[nodiscard]] ::Window root() const noexcept {
        return root_;
    }
    [[nodiscard]] int screen() const noexcept {
        return screen_;
    }
    [[nodiscard]] int dpi() const noexcept {
        return dpi_;
    }
    [[nodiscard]] int file_descriptor() const noexcept;

    void add_peer(X11Peer* peer) noexcept;
    void remove_peer(X11Peer* peer) noexcept;
    void set_process_observer(X11ProcessObserver* observer) noexcept {
        process_observer_ = observer;
    }
    // Drains already-queued server events into every peer, routing by X window id and broadcasting
    // root/display notifications. Never blocks.
    void pump_events();
    // True when any peer has normalized events, input, redraw or pending close; the loop then skips
    // its wait so a wake is not slept through.
    [[nodiscard]] bool has_pending_events() const;

    [[nodiscard]] std::size_t displays(std::span<DisplayInfo> out) const noexcept;

private:
    [[nodiscard]] X11Peer* peer_for(::Window window) const noexcept;
    // Offers `event` to the raw filter that owns it: the routed peer for a window event, or every
    // live peer for a root/display notification (one consume suppresses the whole broadcast).
    [[nodiscard]] bool raw_filter_consumes(XEvent& event, X11Peer* target) const;

    Display* display_ = nullptr;
    ::Window root_ = 0;
    int screen_ = 0;
    int dpi_ = 96;
    X11Peer* peers_[16] = {};
    std::size_t peer_count_ = 0;
    X11ProcessObserver* process_observer_ = nullptr;
};

} // namespace tessera::hal::detail
