// SPDX-License-Identifier: MIT
//
// Files dragged onto a Wayland surface (docs/specs/drag-and-drop-v1.md section 9): the target side
// of `wl_data_device`. An offer of `text/uri-list` over our surface is accepted while enabled; on a
// drop the data is read from a pipe without blocking, from `tick`, which the window's dispatch
// calls and `next_deadline` keeps the loop waking for. Clipboard selection offers arrive on the
// same object and are destroyed unread.

#pragma once

#include "tessera/ui/input.hpp"

#include <cstdint>
#include <limits>
#include <string>

struct wl_registry;
struct wl_seat;
struct wl_surface;
struct wl_data_device;
struct wl_data_device_manager;
struct wl_data_offer;

namespace tessera::hal::detail {

class WaylandFileDrop {
public:
    WaylandFileDrop() = default;
    ~WaylandFileDrop();
    WaylandFileDrop(const WaylandFileDrop&) = delete;
    WaylandFileDrop& operator=(const WaylandFileDrop&) = delete;

    // Binds the `wl_data_device_manager` global; the device appears once a seat is attached too.
    void bind_manager(wl_registry* registry, std::uint32_t name, std::uint32_t version);
    void attach_seat(wl_seat* seat);
    // The surface drags must be over; others belong to another window of the process.
    void set_surface(wl_surface* surface) noexcept {
        surface_ = surface;
    }
    void set_queue(ui::InputQueue* queue) noexcept {
        queue_ = queue;
    }
    void set_enabled(bool enabled);

    // Reads what the source has written so far. Never blocks.
    void tick();
    // When `tick` must run again (steady clock seconds); infinity with no transfer in progress.
    [[nodiscard]] double next_deadline() const noexcept;

    void destroy() noexcept;

private:
    friend struct WaylandFileDropCallbacks;

    struct Offer {
        wl_data_offer* handle = nullptr;
        bool uri_list = false;
        std::uint32_t action = 0; // the action the compositor resolved
    };

    void on_data_offer(wl_data_offer* offer);
    void on_enter(std::uint32_t serial, wl_surface* surface, float x, float y,
                  wl_data_offer* offer);
    void on_motion(float x, float y);
    void on_leave();
    void on_drop();
    void on_selection(wl_data_offer* offer);
    void create_device();
    void push(ui::InputEventType type, std::uint32_t files_token = 0) const;
    void end_drag();
    void finish_transfer(bool complete);
    static void destroy_offer(Offer& offer) noexcept;

    wl_data_device_manager* manager_ = nullptr;
    wl_seat* seat_ = nullptr;
    wl_data_device* device_ = nullptr;
    wl_surface* surface_ = nullptr;
    ui::InputQueue* queue_ = nullptr;
    Offer incoming_; // announced, not yet entered or made the selection
    Offer drag_;     // the offer of the drag in progress
    std::uint32_t version_ = 0;
    bool enabled_ = false;
    bool over_ = false; // a move was queued, so a leave is owed
    int read_fd_ = -1;  // the pipe of a dropped offer
    std::string received_;
    double give_up_s_ = std::numeric_limits<double>::infinity();
    float x_ = 0.0f;
    float y_ = 0.0f;
};

} // namespace tessera::hal::detail
