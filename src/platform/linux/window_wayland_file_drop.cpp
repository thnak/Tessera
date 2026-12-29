// SPDX-License-Identifier: MIT

#include "tessera/hal/timer/steady_time.hpp"
#include "window_wayland_file_drop.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <fcntl.h>
#include <string_view>
#include <unistd.h>
#include <utility>
#include <wayland-client.h>

namespace tessera::hal::detail {
namespace {

constexpr std::string_view kUriList = "text/uri-list";
constexpr std::uint32_t kDataDeviceVersion = 3; // 3 adds drag actions and `finish`
// A source that stops writing is given up on, so its offer and pipe do not stay open.
constexpr double kTransferTimeoutSeconds = 5.0;
constexpr double kPollSeconds = 0.005;

} // namespace

struct WaylandFileDropCallbacks {
    static WaylandFileDrop& self(void* data) {
        return *static_cast<WaylandFileDrop*>(data);
    }
    static void data_offer(void* data, wl_data_device*, wl_data_offer* offer) {
        self(data).on_data_offer(offer);
    }
    static void enter(void* data, wl_data_device*, std::uint32_t serial, wl_surface* surface,
                      wl_fixed_t x, wl_fixed_t y, wl_data_offer* offer) {
        self(data).on_enter(serial, surface, static_cast<float>(wl_fixed_to_double(x)),
                            static_cast<float>(wl_fixed_to_double(y)), offer);
    }
    static void leave(void* data, wl_data_device*) {
        self(data).on_leave();
    }
    static void motion(void* data, wl_data_device*, std::uint32_t, wl_fixed_t x, wl_fixed_t y) {
        self(data).on_motion(static_cast<float>(wl_fixed_to_double(x)),
                             static_cast<float>(wl_fixed_to_double(y)));
    }
    static void drop(void* data, wl_data_device*) {
        self(data).on_drop();
    }
    static void selection(void* data, wl_data_device*, wl_data_offer* offer) {
        self(data).on_selection(offer);
    }

    static void offered_type(void* data, wl_data_offer* offer, const char* mime) {
        WaylandFileDrop& drop = self(data);
        if (offer == drop.incoming_.handle && mime != nullptr && kUriList == mime) {
            drop.incoming_.uri_list = true;
        }
    }
    static void source_actions(void*, wl_data_offer*, std::uint32_t) {}
    static void action(void* data, wl_data_offer* offer, std::uint32_t action) {
        WaylandFileDrop& drop = self(data);
        if (offer == drop.drag_.handle) {
            drop.drag_.action = action;
        }
    }
};

namespace {

const wl_data_device_listener kDeviceListener = {
    WaylandFileDropCallbacks::data_offer, WaylandFileDropCallbacks::enter,
    WaylandFileDropCallbacks::leave,      WaylandFileDropCallbacks::motion,
    WaylandFileDropCallbacks::drop,       WaylandFileDropCallbacks::selection,
};

const wl_data_offer_listener kOfferListener = {
    WaylandFileDropCallbacks::offered_type,
    WaylandFileDropCallbacks::source_actions,
    WaylandFileDropCallbacks::action,
};

} // namespace

WaylandFileDrop::~WaylandFileDrop() {
    destroy();
}

void WaylandFileDrop::bind_manager(wl_registry* registry, std::uint32_t name,
                                   std::uint32_t version) {
    if (manager_ != nullptr) {
        return;
    }
    version_ = std::min(version, kDataDeviceVersion);
    manager_ = static_cast<wl_data_device_manager*>(
        wl_registry_bind(registry, name, &wl_data_device_manager_interface, version_));
    create_device();
}

void WaylandFileDrop::attach_seat(wl_seat* seat) {
    if (seat_ == nullptr) {
        seat_ = seat;
        create_device();
    }
}

void WaylandFileDrop::create_device() {
    if (device_ != nullptr || manager_ == nullptr || seat_ == nullptr) {
        return;
    }
    device_ = wl_data_device_manager_get_data_device(manager_, seat_);
    wl_data_device_add_listener(device_, &kDeviceListener, this);
}

void WaylandFileDrop::set_enabled(bool enabled) {
    if (enabled == enabled_) {
        return;
    }
    enabled_ = enabled;
    if (!enabled) {
        end_drag();
    }
}

void WaylandFileDrop::on_data_offer(wl_data_offer* offer) {
    destroy_offer(incoming_);
    incoming_.handle = offer;
    wl_data_offer_add_listener(offer, &kOfferListener, this);
}

void WaylandFileDrop::on_enter(std::uint32_t serial, wl_surface* surface, float x, float y,
                               wl_data_offer* offer) {
    if (read_fd_ >= 0) {
        finish_transfer(false); // a new drag before the last one was read
    }
    end_drag();
    if (offer == nullptr || offer != incoming_.handle) {
        return;
    }
    drag_ = std::exchange(incoming_, {});
    const bool take = enabled_ && drag_.uri_list && surface == surface_;
    wl_data_offer_accept(offer, serial, take ? kUriList.data() : nullptr);
    if (version_ >= WL_DATA_OFFER_SET_ACTIONS_SINCE_VERSION) {
        const std::uint32_t actions =
            take ? static_cast<std::uint32_t>(WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY)
                 : static_cast<std::uint32_t>(WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE);
        wl_data_offer_set_actions(offer, actions, actions);
    }
    if (take) {
        over_ = true;
        on_motion(x, y);
    }
}

void WaylandFileDrop::on_motion(float x, float y) {
    x_ = x;
    y_ = y;
    if (over_) {
        push(ui::InputEventType::FileDragMove);
    }
}

void WaylandFileDrop::on_leave() {
    // A compositor may send a leave after the drop; the transfer keeps its offer.
    if (read_fd_ < 0) {
        end_drag();
    }
}

void WaylandFileDrop::on_drop() {
    if (!over_ || drag_.handle == nullptr) {
        return;
    }
    std::array<int, 2> ends{-1, -1};
    if (pipe2(ends.data(), O_CLOEXEC) != 0) {
        end_drag();
        return;
    }
    // Only our end is non-blocking: a source may not expect EAGAIN from the pipe it writes.
    (void)fcntl(ends[0], F_SETFL, O_NONBLOCK);
    wl_data_offer_receive(drag_.handle, kUriList.data(), ends[1]);
    (void)close(ends[1]);
    read_fd_ = ends[0];
    received_.clear();
    give_up_s_ = steady_now_seconds() + kTransferTimeoutSeconds;
}

void WaylandFileDrop::on_selection(wl_data_offer* offer) {
    // The clipboard's offer: not ours to read.
    if (offer != nullptr && offer == incoming_.handle) {
        destroy_offer(incoming_);
    }
}

void WaylandFileDrop::tick() {
    if (read_fd_ < 0) {
        return;
    }
    std::array<char, 4096> chunk{};
    for (;;) {
        const ssize_t count = read(read_fd_, chunk.data(), chunk.size());
        if (count > 0) {
            received_.append(chunk.data(), static_cast<std::size_t>(count));
            if (received_.size() > ui::kMaxUriListBytes) {
                finish_transfer(true); // the parser refuses the over-long payload
                return;
            }
            continue;
        }
        if (count == 0) {
            finish_transfer(true);
        } else if (errno == EINTR) {
            continue;
        } else if (errno != EAGAIN || steady_now_seconds() > give_up_s_) {
            finish_transfer(false);
        }
        return;
    }
}

double WaylandFileDrop::next_deadline() const noexcept {
    return read_fd_ >= 0 ? steady_now_seconds() + kPollSeconds
                         : std::numeric_limits<double>::infinity();
}

void WaylandFileDrop::finish_transfer(bool complete) {
    (void)close(read_fd_);
    read_fd_ = -1;
    give_up_s_ = std::numeric_limits<double>::infinity();
    ui::FileList files = complete ? ui::parse_uri_list(received_) : ui::FileList{};
    received_ = {};
    if (complete && !files.empty() && queue_ != nullptr && drag_.handle != nullptr) {
        if (version_ >= WL_DATA_OFFER_FINISH_SINCE_VERSION && !files.paths.empty() &&
            drag_.action != WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE) {
            wl_data_offer_finish(drag_.handle); // an error without a resolved action
        }
        over_ = false; // the drop ends the engine's file drag by itself
        push(ui::InputEventType::FileDrop, queue_->stage_files(std::move(files)));
    }
    end_drag();
}

void WaylandFileDrop::end_drag() {
    if (read_fd_ >= 0) {
        (void)close(read_fd_);
        read_fd_ = -1;
        received_ = {};
    }
    if (over_) {
        push(ui::InputEventType::FileDragLeave);
        over_ = false;
    }
    destroy_offer(drag_);
}

void WaylandFileDrop::push(ui::InputEventType type, std::uint32_t files_token) const {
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

void WaylandFileDrop::destroy_offer(Offer& offer) noexcept {
    if (offer.handle != nullptr) {
        wl_data_offer_destroy(offer.handle);
    }
    offer = {};
}

void WaylandFileDrop::destroy() noexcept {
    queue_ = nullptr; // the queue may be gone already
    end_drag();
    destroy_offer(incoming_);
    if (device_ != nullptr) {
        if (version_ >= WL_DATA_DEVICE_RELEASE_SINCE_VERSION) {
            wl_data_device_release(device_);
        } else {
            wl_data_device_destroy(device_);
        }
        device_ = nullptr;
    }
    if (manager_ != nullptr) {
        wl_data_device_manager_destroy(manager_);
        manager_ = nullptr;
    }
    seat_ = nullptr;
    surface_ = nullptr;
}

} // namespace tessera::hal::detail
