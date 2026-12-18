// SPDX-License-Identifier: MIT
//
// Bounded event dispatch for the Wayland backend (issue #155; ADR-142 landing 2). The connection
// owns the one wl_display for the process; windows borrow it and register as peers. The canonical
// libwayland client loop (`wl_display_prepare_read`, flush, poll, read_events, dispatch_pending)
// stays here so both bring-up and the platform wait use the same protocol.

#pragma once

#include <cstddef>

struct wl_display;

namespace tessera::hal::detail {

class WaylandPeer {
public:
    virtual ~WaylandPeer() = default;
    // Called after one dispatch (or a lost connection) on the UI thread.
    virtual void wayland_after_dispatch(bool connection_ok) = 0;
    [[nodiscard]] virtual bool wayland_has_pending_events() const = 0;
    // Relative seconds until this peer next needs a pump (+infinity when none).
    [[nodiscard]] virtual double wayland_next_deadline_seconds() const = 0;
};

class WaylandConnection final {
public:
    WaylandConnection() = default;
    ~WaylandConnection();

    WaylandConnection(const WaylandConnection&) = delete;
    WaylandConnection& operator=(const WaylandConnection&) = delete;

    // Connects to the compositor named by the environment (`WAYLAND_DISPLAY`). False when there is
    // no compositor to reach; the caller owns the diagnostic.
    bool connect();

    // Dispatches already-queued events and flushes outgoing requests. False once the connection is
    // gone (EPIPE after a compositor-side protocol error or a stopped compositor).
    bool pump();

    // One bounded slice used during window bring-up: waits at most until `deadline` (monotonic
    // seconds) for the compositor, then dispatches whatever arrived. False when the connection
    // ended. No wake/source join: bring-up is not the app loop.
    bool wait_once(double deadline);

    // Pumps the display and notifies every registered peer. False once the connection is lost.
    bool dispatch_all();

    void add_peer(WaylandPeer* peer) noexcept;
    void remove_peer(WaylandPeer* peer) noexcept;
    [[nodiscard]] bool has_pending_events() const;
    // Relative seconds until any peer needs a pump (+infinity when none).
    [[nodiscard]] double next_deadline() const;

    enum class PrepareState : unsigned char {
        Waiting, // prepare_read succeeded: caller polls and then finishes or cancels the read
        Ready,   // events were queued and dispatched; caller should pump again
        Lost,
    };
    [[nodiscard]] PrepareState prepare_read();
    // Ends a prepared read. `display_ready` true when poll reported the display fd readable; false
    // cancels the read. Returns false when the connection was lost.
    bool finish_read(bool display_ready);
    void cancel_read() noexcept;

    [[nodiscard]] int file_descriptor() const noexcept;

    // True after a failed read/write. Sticky: a lost Wayland connection cannot be resumed.
    [[nodiscard]] bool lost() const noexcept {
        return lost_;
    }

    [[nodiscard]] wl_display* display() const noexcept {
        return display_;
    }

    // Flushes and disconnects. Safe twice, and safe on a connection that never succeeded.
    void disconnect() noexcept;

    // Abandons the connection without closing it. Only for a foreign-thread teardown.
    void leak() noexcept {
        display_ = nullptr;
        lost_ = false;
    }

private:
    wl_display* display_ = nullptr;
    bool lost_ = false;
    WaylandPeer* peers_[16] = {};
    std::size_t peer_count_ = 0;
};

} // namespace tessera::hal::detail
