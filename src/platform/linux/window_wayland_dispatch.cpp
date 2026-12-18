// SPDX-License-Identifier: MIT
//
// Bounded libwayland dispatch (issue #155). See window_wayland_dispatch.hpp for the contract.

#include "tessera/hal/timer/steady_time.hpp"
#include "window_wayland_dispatch.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <poll.h>
#include <wayland-client.h>

namespace tessera::hal::detail {

WaylandConnection::~WaylandConnection() {
    disconnect();
}

bool WaylandConnection::connect() {
    if (display_ != nullptr) {
        return true;
    }
    // A null name lets libwayland read the environment, which is what makes an injected socket path
    // (the tests) work without this file knowing about it.
    display_ = wl_display_connect(nullptr);
    return display_ != nullptr;
}

bool WaylandConnection::pump() {
    if (display_ == nullptr || lost_) {
        return false;
    }
    if (wl_display_dispatch_pending(display_) < 0) {
        lost_ = true;
        return false;
    }
    if (wl_display_flush(display_) < 0 && errno != EAGAIN) {
        lost_ = true;
        return false;
    }
    return true;
}

bool WaylandConnection::dispatch_all() {
    const bool ok = pump();
    const std::size_t count = peer_count_;
    for (std::size_t index = 0; index < count; ++index) {
        if (index < peer_count_ && peers_[index] != nullptr) {
            peers_[index]->wayland_after_dispatch(ok && !lost_);
        }
    }
    return ok && !lost_;
}

void WaylandConnection::add_peer(WaylandPeer* peer) noexcept {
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

void WaylandConnection::remove_peer(WaylandPeer* peer) noexcept {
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

bool WaylandConnection::has_pending_events() const {
    for (std::size_t index = 0; index < peer_count_; ++index) {
        if (peers_[index] != nullptr && peers_[index]->wayland_has_pending_events()) {
            return true;
        }
    }
    return false;
}

double WaylandConnection::next_deadline() const {
    double next = std::numeric_limits<double>::infinity();
    for (std::size_t index = 0; index < peer_count_; ++index) {
        if (peers_[index] != nullptr) {
            next = std::min(next, peers_[index]->wayland_next_deadline_seconds());
        }
    }
    return next > 0.0 ? next : 0.0;
}

int WaylandConnection::file_descriptor() const noexcept {
    return display_ != nullptr ? wl_display_get_fd(display_) : -1;
}

WaylandConnection::PrepareState WaylandConnection::prepare_read() {
    if (display_ == nullptr || lost_) {
        return PrepareState::Lost;
    }
    while (wl_display_prepare_read(display_) != 0) {
        if (errno != EAGAIN) {
            lost_ = true;
            return PrepareState::Lost;
        }
        // Events are already queued: dispatch them instead of waiting for more.
        if (wl_display_dispatch_pending(display_) < 0) {
            lost_ = true;
            return PrepareState::Lost;
        }
        return PrepareState::Ready;
    }
    if (wl_display_flush(display_) < 0 && errno != EAGAIN) {
        wl_display_cancel_read(display_);
        lost_ = true;
        return PrepareState::Lost;
    }
    return PrepareState::Waiting;
}

bool WaylandConnection::finish_read(bool display_ready) {
    if (display_ == nullptr || lost_) {
        return false;
    }
    if (!display_ready) {
        wl_display_cancel_read(display_);
        return true;
    }
    // read_events() observes a disconnect as -1/EPIPE, so it is called even when the same poll
    // reports POLLERR/POLLHUP.
    if (wl_display_read_events(display_) < 0) {
        lost_ = true;
        return false;
    }
    if (wl_display_dispatch_pending(display_) < 0) {
        lost_ = true;
        return false;
    }
    return true;
}

void WaylandConnection::cancel_read() noexcept {
    if (display_ != nullptr && !lost_) {
        wl_display_cancel_read(display_);
    }
}

bool WaylandConnection::wait_once(double deadline) {
    if (display_ == nullptr || lost_) {
        return false;
    }
    for (;;) {
        const PrepareState state = prepare_read();
        if (state == PrepareState::Lost) {
            return false;
        }
        if (state == PrepareState::Ready) {
            if (wl_display_dispatch_pending(display_) < 0) {
                lost_ = true;
                return false;
            }
            // Check whether the ready dispatch produced something callers can observe; if not,
            // loop and prepare again.
            continue;
        }
        const double remaining = seconds_until(steady_now_seconds(), deadline);
        if (remaining <= 0.0) {
            wl_display_cancel_read(display_);
            return true;
        }
        const double wait_milliseconds = std::max(1.0, std::ceil(remaining * 1000.0));
        const int milliseconds = wait_milliseconds >= static_cast<double>(INT_MAX)
                                     ? INT_MAX
                                     : static_cast<int>(wait_milliseconds);
        pollfd descriptor{};
        descriptor.fd = wl_display_get_fd(display_);
        descriptor.events = POLLIN;
        const int result = poll(&descriptor, 1, milliseconds);
        if (result > 0) {
            if (!finish_read(true)) {
                return false;
            }
            return true;
        }
        wl_display_cancel_read(display_);
        if (result == 0) {
            return true;
        }
        if (errno != EINTR) {
            return true;
        }
    }
}

void WaylandConnection::disconnect() noexcept {
    if (display_ == nullptr) {
        return;
    }
    (void)wl_display_flush(display_);
    wl_display_disconnect(display_);
    display_ = nullptr;
    lost_ = false;
}

} // namespace tessera::hal::detail
