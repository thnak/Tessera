// SPDX-License-Identifier: MIT
//
// The wl_data_device half of the fake Wayland compositor (harness/fake_wayland_compositor.hpp):
// a drag of one data offer over the window's surface, driven by commands the test posts. It records
// what the client asked of the offer and writes the payload into the pipe the client hands over.

#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <unistd.h>
#include <wayland-server.h>

namespace fake_wayland {

class FakeDataDevice {
public:
    explicit FakeDataDevice(wl_display* display)
        : display_(display) {
        wl_global_create(display, &wl_data_device_manager_interface, 3, this, &bind_manager);
    }

    void set_surface(wl_resource* surface) {
        surface_ = surface;
    }

    void run_commands() {
        std::deque<std::function<void()>> batch;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            batch.swap(commands_);
        }
        for (auto& command : batch) {
            command();
        }
    }

    [[nodiscard]] bool ready() const {
        return ready_.load();
    }

    // Offers `mime` (one type) and enters the surface at (x, y). `payload` is written when the
    // client asks to receive it; with `hang` the pipe is kept open and never written.
    void enter(std::string mime, std::string payload, double x, double y, bool hang = false) {
        post([this, mime = std::move(mime), payload = std::move(payload), x, y, hang] {
            payload_ = payload;
            hang_ = hang;
            offer_ = wl_resource_create(wl_resource_get_client(device_), &wl_data_offer_interface,
                                        wl_resource_get_version(device_), 0);
            static const struct wl_data_offer_interface kImpl = {&accept, &receive, &destroy,
                                                                 &finish, &set_actions};
            wl_resource_set_implementation(offer_, &kImpl, this, [](wl_resource* gone) {
                auto* self = static_cast<FakeDataDevice*>(wl_resource_get_user_data(gone));
                if (self->offer_ == gone) {
                    self->offer_ = nullptr;
                }
                ++self->destroyed_;
            });
            wl_data_device_send_data_offer(device_, offer_);
            wl_data_offer_send_offer(offer_, mime.c_str());
            wl_data_device_send_enter(device_, wl_display_next_serial(display_), surface_,
                                      wl_fixed_from_double(x), wl_fixed_from_double(y), offer_);
        });
    }
    void motion(double x, double y) {
        post([this, x, y] {
            wl_data_device_send_motion(device_, 0, wl_fixed_from_double(x),
                                       wl_fixed_from_double(y));
        });
    }
    void leave() {
        post([this] { wl_data_device_send_leave(device_); });
    }
    void drop() {
        post([this] { wl_data_device_send_drop(device_); });
    }

    // What the client did with the offers.
    [[nodiscard]] int accepted() const {
        return accepted_.load(); // accepts with a mime type
    }
    [[nodiscard]] int refused() const {
        return refused_.load(); // accepts with none
    }
    [[nodiscard]] int finished() const {
        return finished_.load();
    }
    [[nodiscard]] int destroyed() const {
        return destroyed_.load();
    }

    ~FakeDataDevice() {
        close_held();
    }
    void close_held() {
        if (held_ >= 0) {
            (void)::close(held_);
            held_ = -1;
        }
    }

private:
    void post(std::function<void()> command) {
        const std::lock_guard<std::mutex> lock(mutex_);
        commands_.push_back(std::move(command));
    }

    static FakeDataDevice& from(wl_resource* resource) {
        return *static_cast<FakeDataDevice*>(wl_resource_get_user_data(resource));
    }

    static void bind_manager(wl_client* client, void* data, std::uint32_t version,
                             std::uint32_t id) {
        wl_resource* manager = wl_resource_create(client, &wl_data_device_manager_interface,
                                                  static_cast<int>(version), id);
        static const struct wl_data_device_manager_interface kImpl = {
            [](wl_client*, wl_resource*, std::uint32_t) {}, &get_data_device};
        wl_resource_set_implementation(manager, &kImpl, data, nullptr);
    }

    static void get_data_device(wl_client* client, wl_resource* manager, std::uint32_t id,
                                wl_resource*) {
        FakeDataDevice& self = from(manager);
        self.device_ = wl_resource_create(client, &wl_data_device_interface,
                                          wl_resource_get_version(manager), id);
        static const struct wl_data_device_interface kImpl = {
            [](wl_client*, wl_resource*, wl_resource*, wl_resource*, wl_resource*, std::uint32_t) {
            },
            [](wl_client*, wl_resource*, wl_resource*, std::uint32_t) {},
            [](wl_client*, wl_resource* device) { wl_resource_destroy(device); }};
        wl_resource_set_implementation(self.device_, &kImpl, &self, nullptr);
        self.ready_.store(true);
    }

    static void accept(wl_client*, wl_resource* offer, std::uint32_t, const char* mime) {
        ++(mime != nullptr ? from(offer).accepted_ : from(offer).refused_);
    }
    static void receive(wl_client*, wl_resource* offer, const char*, std::int32_t fd) {
        FakeDataDevice& self = from(offer);
        if (self.hang_) {
            self.close_held();
            self.held_ = fd;
            return;
        }
        std::size_t written = 0;
        while (written < self.payload_.size()) {
            const ssize_t count =
                ::write(fd, self.payload_.data() + written, self.payload_.size() - written);
            if (count <= 0) {
                break; // the client stopped reading
            }
            written += static_cast<std::size_t>(count);
        }
        (void)::close(fd);
    }
    static void destroy(wl_client*, wl_resource* offer) {
        wl_resource_destroy(offer);
    }
    static void finish(wl_client*, wl_resource* offer) {
        ++from(offer).finished_;
    }
    static void set_actions(wl_client*, wl_resource* offer, std::uint32_t actions,
                            std::uint32_t preferred) {
        if (actions != 0) {
            wl_data_offer_send_action(offer, preferred);
        }
    }

    wl_display* display_ = nullptr;
    wl_resource* surface_ = nullptr;
    wl_resource* device_ = nullptr;
    wl_resource* offer_ = nullptr;
    std::string payload_;
    bool hang_ = false;
    int held_ = -1;
    std::mutex mutex_;
    std::deque<std::function<void()>> commands_;
    std::atomic<bool> ready_{false};
    std::atomic<int> accepted_{0};
    std::atomic<int> refused_{0};
    std::atomic<int> finished_{0};
    std::atomic<int> destroyed_{0};
};

} // namespace fake_wayland
