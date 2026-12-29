// SPDX-License-Identifier: MIT
//
// Files dragged onto an X11 window: the XDND protocol, version 5, target side only
// (docs/specs/drag-and-drop-v1.md section 9). The window advertises `XdndAware` while enabled,
// answers every position with `XdndStatus`, and on a drop converts `XdndSelection` to
// `text/uri-list`. All of it is event driven: nothing waits for the source.

#pragma once

#include "tessera/ui/input.hpp" // before Xlib, whose macros rewrite its enumerators

#include <X11/Xlib.h>

namespace tessera::hal::detail {

class X11FileDrop {
public:
    void attach(Display* display, ::Window window, ::Window root);
    void set_queue(ui::InputQueue* queue) {
        queue_ = queue;
    }
    void set_enabled(bool enabled);

    // True when the event belonged to XDND. `scale` converts window pixels to logical pixels.
    bool handle(const XEvent& event, float scale);

private:
    struct Atoms {
        Atom aware = 0;
        Atom enter = 0;
        Atom position = 0;
        Atom status = 0;
        Atom leave = 0;
        Atom drop = 0;
        Atom finished = 0;
        Atom selection = 0;
        Atom type_list = 0;
        Atom uri_list = 0;
        Atom action_copy = 0;
        Atom incr = 0;
        Atom transfer = 0; // the property the source writes the data to
    };

    void on_enter(const XClientMessageEvent& message);
    void on_position(const XClientMessageEvent& message, float scale);
    void on_drop(const XClientMessageEvent& message);
    void on_selection(const XSelectionEvent& event);
    void send(Atom type, long flags, long data2, long data3, long data4) const;
    void finish(bool accepted);
    void push(ui::InputEventType type, std::uint32_t files_token = 0) const;
    void leave();
    [[nodiscard]] bool offers_uri_list(const XClientMessageEvent& message) const;

    Display* display_ = nullptr;
    ::Window window_ = 0;
    ::Window root_ = 0;
    ui::InputQueue* queue_ = nullptr;
    Atoms atoms_{};
    ::Window source_ = 0;
    bool enabled_ = false;
    bool uri_list_ = false; // the current source offers files
    bool over_ = false;     // a move was queued, so a leave is owed
    bool dropping_ = false; // waiting for the selection
    float x_ = 0.0f;
    float y_ = 0.0f;
};

} // namespace tessera::hal::detail
