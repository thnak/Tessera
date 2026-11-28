// SPDX-License-Identifier: MIT
//
// The wl_seat half of the fake Wayland compositor (harness/fake_wayland_compositor.hpp): one seat
// with a pointer and a keyboard whose events a test commands. libwayland-server is
// single-threaded, so the test thread only queues closures and the compositor loop calls
// run_commands(). Pointer and keyboard commands are dropped until the client has bound the device,
// so a test waits for pointer_ready()/keyboard_ready() first.

#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-server.h>

#ifdef TESSERA_HAS_WAYLAND_CURSOR_SHAPE
// Compiled into the window backend from the same protocol XML (see fake_wayland_compositor.hpp).
extern "C" {
extern const struct wl_interface wp_cursor_shape_manager_v1_interface;
extern const struct wl_interface wp_cursor_shape_device_v1_interface;
}
#endif

namespace fake_wayland {

class FakeSeat {
public:
    explicit FakeSeat(wl_display* display)
        : display_(display) {}

    // The surface pointer/keyboard focus is sent to (the window's wl_surface).
    void set_surface(wl_resource* surface) {
        surface_ = surface;
    }

    // The wl_global bind callback; `data` is the FakeSeat.
    static void bind(wl_client* client, void* data, std::uint32_t version, std::uint32_t id) {
        auto* self = static_cast<FakeSeat*>(data);
        wl_resource* resource =
            wl_resource_create(client, &wl_seat_interface, static_cast<int>(version), id);
        static const struct wl_seat_interface kImpl = {&FakeSeat::get_pointer,
                                                       &FakeSeat::get_keyboard,
                                                       &FakeSeat::get_touch, destroy_resource};
        wl_resource_set_implementation(resource, &kImpl, self, [](wl_resource* destroyed) {
            static_cast<FakeSeat*>(wl_resource_get_user_data(destroyed))->seat_res_ = nullptr;
        });
        self->seat_res_ = resource;
        wl_resource_post_event(resource, WL_SEAT_CAPABILITIES, self->caps_);
    }

#ifdef TESSERA_HAS_WAYLAND_CURSOR_SHAPE
    // The wp_cursor_shape_manager_v1 global the compositor advertises; `data` is the FakeSeat.
    static void bind_cursor_shape(wl_client* client, void* data, std::uint32_t version,
                                  std::uint32_t id) {
        wl_resource* resource = wl_resource_create(client, &wp_cursor_shape_manager_v1_interface,
                                                   static_cast<int>(version), id);
        // destroy, get_pointer(id, wl_pointer), get_tablet_tool_v2(id, tool)
        struct ManagerImpl {
            void (*destroy)(wl_client*, wl_resource*);
            void (*get_pointer)(wl_client*, wl_resource*, std::uint32_t, wl_resource*);
            void (*get_tablet_tool_v2)(wl_client*, wl_resource*, std::uint32_t, wl_resource*);
        };
        static const ManagerImpl kImpl = {
            destroy_resource, &FakeSeat::get_shape_device,
            [](wl_client*, wl_resource*, std::uint32_t, wl_resource*) {}};
        wl_resource_set_implementation(resource, &kImpl, data, nullptr);
    }
#endif

    // Runs the queued commands; called by the compositor thread.
    void run_commands() {
        std::deque<std::function<void()>> batch;
        {
            const std::lock_guard<std::mutex> lock(commands_mutex_);
            batch.swap(commands_);
        }
        for (auto& command : batch) {
            command();
        }
    }

    [[nodiscard]] bool pointer_ready() const {
        return pointer_ready_.load();
    }
    [[nodiscard]] bool keyboard_ready() const {
        return keyboard_ready_.load();
    }
    [[nodiscard]] bool touch_ready() const {
        return touch_ready_.load();
    }

    // wl_touch (needs capability bit 2 advertised through set_capabilities(7)). The id is the
    // compositor's touch point id; every change is followed by wl_touch.frame.
    void touch_down(std::int32_t id, double x, double y) {
        post([this, id, x, y] {
            send_touch(WL_TOUCH_DOWN, next_serial(), 0u, surface_, id, wl_fixed_from_double(x),
                       wl_fixed_from_double(y));
        });
    }
    void touch_motion(std::int32_t id, double x, double y) {
        post([this, id, x, y] {
            send_touch(WL_TOUCH_MOTION, 0u, id, wl_fixed_from_double(x), wl_fixed_from_double(y));
        });
    }
    void touch_up(std::int32_t id) {
        post([this, id] { send_touch(WL_TOUCH_UP, next_serial(), 0u, id); });
    }
    void touch_cancel() {
        post([this] { send_touch(WL_TOUCH_CANCEL); });
    }

    // What the client asked of the pointer shape: wp_cursor_shape_device_v1.set_shape and
    // wl_pointer.set_cursor (a null surface hides the cursor). Counts and the last request, plus
    // the serial of the latest wl_pointer.enter this seat sent.
    [[nodiscard]] int shape_calls() const {
        return shape_calls_.load();
    }
    [[nodiscard]] std::uint32_t last_shape() const {
        return last_shape_.load();
    }
    [[nodiscard]] std::uint32_t last_shape_serial() const {
        return last_shape_serial_.load();
    }
    [[nodiscard]] int hide_calls() const {
        return hide_calls_.load();
    }
    [[nodiscard]] std::uint32_t enter_serial() const {
        return enter_serial_.load();
    }

    // The xkb keymap text the keyboard announces when it binds (call before the window opens), and
    // the repeat_info it sends. Without a keymap the seat announces NO_KEYMAP.
    void set_keymap(std::string text) {
        const std::lock_guard<std::mutex> lock(keymap_mutex_);
        keymap_ = std::move(text);
    }
    void set_repeat_info(std::int32_t rate, std::int32_t delay_ms) {
        repeat_rate_.store(rate);
        repeat_delay_.store(delay_ms);
    }
    // Sends a new keymap to the bound keyboard (a layout switch or a keymap reload).
    void send_keymap(std::string text) {
        post([this, text = std::move(text)] {
            if (keyboard_res_ != nullptr) {
                send_keymap_fd(keyboard_res_, text);
            }
        });
    }

    // Re-advertises the seat capabilities (bit 0 pointer, bit 1 keyboard).
    void set_capabilities(std::uint32_t caps) {
        post([this, caps] {
            caps_ = caps;
            if (seat_res_ != nullptr) {
                wl_resource_post_event(seat_res_, WL_SEAT_CAPABILITIES, caps);
            }
        });
    }
    void pointer_enter(double x, double y) {
        post([this, x, y] {
            if (pointer_res_ != nullptr && surface_ != nullptr) {
                const std::uint32_t serial = next_serial();
                enter_serial_.store(serial);
                wl_resource_post_event(pointer_res_, WL_POINTER_ENTER, serial, surface_,
                                       wl_fixed_from_double(x), wl_fixed_from_double(y));
            }
        });
    }
    void pointer_motion(double x, double y) {
        post([this, x, y] {
            send_pointer(WL_POINTER_MOTION, 0u, wl_fixed_from_double(x), wl_fixed_from_double(y));
        });
    }
    void pointer_button(std::uint32_t code, bool pressed) {
        post([this, code, pressed] {
            send_pointer(WL_POINTER_BUTTON, next_serial(), 0u, code, pressed ? 1u : 0u);
        });
    }
    void pointer_axis(std::uint32_t axis, double value) {
        post([this, axis, value] {
            send_pointer(WL_POINTER_AXIS, 0u, axis, wl_fixed_from_double(value));
        });
    }
    void pointer_leave() {
        post([this] {
            if (pointer_res_ != nullptr && surface_ != nullptr) {
                wl_resource_post_event(pointer_res_, WL_POINTER_LEAVE, next_serial(), surface_);
            }
        });
    }
    void keyboard_enter() {
        post([this] {
            if (keyboard_res_ != nullptr && surface_ != nullptr) {
                wl_array keys;
                wl_array_init(&keys);
                wl_resource_post_event(keyboard_res_, WL_KEYBOARD_ENTER, next_serial(), surface_,
                                       &keys);
                wl_array_release(&keys);
            }
        });
    }
    void key(std::uint32_t code, bool pressed) {
        post([this, code, pressed] {
            if (keyboard_res_ != nullptr) {
                wl_resource_post_event(keyboard_res_, WL_KEYBOARD_KEY, next_serial(), 0u, code,
                                       pressed ? 1u : 0u);
            }
        });
    }
    void modifiers(std::uint32_t depressed, std::uint32_t locked) {
        post([this, depressed, locked] {
            if (keyboard_res_ != nullptr) {
                wl_resource_post_event(keyboard_res_, WL_KEYBOARD_MODIFIERS, next_serial(),
                                       depressed, 0u, locked, 0u);
            }
        });
    }
    void keyboard_leave() {
        post([this] {
            if (keyboard_res_ != nullptr && surface_ != nullptr) {
                wl_resource_post_event(keyboard_res_, WL_KEYBOARD_LEAVE, next_serial(), surface_);
            }
        });
    }

private:
    static void destroy_resource(wl_client*, wl_resource* resource) {
        wl_resource_destroy(resource);
    }
    // wl_keyboard.keymap: format 1 (xkb_v1), an fd and the size including the trailing NUL.
    static void send_keymap_fd(wl_resource* keyboard, const std::string& text) {
        const int fd = memfd_create("tessera-fake-keymap", MFD_CLOEXEC);
        if (fd < 0) {
            return;
        }
        const std::size_t size = text.size() + 1;
        if (write(fd, text.c_str(), size) == static_cast<ssize_t>(size)) {
            wl_resource_post_event(keyboard, WL_KEYBOARD_KEYMAP,
                                   static_cast<std::uint32_t>(WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1), fd,
                                   static_cast<std::uint32_t>(size));
        }
        close(fd);
    }
    static void set_cursor(wl_client*, wl_resource* pointer, std::uint32_t, wl_resource* surface,
                           std::int32_t, std::int32_t) {
        if (surface == nullptr) {
            static_cast<FakeSeat*>(wl_resource_get_user_data(pointer))->hide_calls_.fetch_add(1);
        }
    }

    void post(std::function<void()> command) {
        const std::lock_guard<std::mutex> lock(commands_mutex_);
        commands_.push_back(std::move(command));
    }

    std::uint32_t next_serial() {
        return wl_display_next_serial(display_);
    }

    template<typename... Args> void send_touch(std::uint32_t opcode, Args... args) {
        if (touch_res_ == nullptr) {
            return;
        }
        wl_resource_post_event(touch_res_, opcode, args...);
        if (opcode != WL_TOUCH_CANCEL) {
            wl_resource_post_event(touch_res_, WL_TOUCH_FRAME);
        }
    }

    template<typename... Args> void send_pointer(std::uint32_t opcode, Args... args) {
        if (pointer_res_ == nullptr) {
            return;
        }
        wl_resource_post_event(pointer_res_, opcode, args...);
        wl_resource_post_event(pointer_res_, WL_POINTER_FRAME);
    }

    static void get_pointer(wl_client* client, wl_resource* seat, std::uint32_t id) {
        auto* self = static_cast<FakeSeat*>(wl_resource_get_user_data(seat));
        wl_resource* resource =
            wl_resource_create(client, &wl_pointer_interface, wl_resource_get_version(seat), id);
        static const struct wl_pointer_interface kImpl = {set_cursor, destroy_resource};
        wl_resource_set_implementation(resource, &kImpl, self, [](wl_resource* destroyed) {
            auto* owner = static_cast<FakeSeat*>(wl_resource_get_user_data(destroyed));
            owner->pointer_res_ = nullptr;
            owner->pointer_ready_.store(false);
        });
        self->pointer_res_ = resource;
        self->pointer_ready_.store(true);
    }

#ifdef TESSERA_HAS_WAYLAND_CURSOR_SHAPE
    static void get_shape_device(wl_client* client, wl_resource* manager, std::uint32_t id,
                                 wl_resource*) {
        auto* self = static_cast<FakeSeat*>(wl_resource_get_user_data(manager));
        wl_resource* resource = wl_resource_create(client, &wp_cursor_shape_device_v1_interface,
                                                   wl_resource_get_version(manager), id);
        struct DeviceImpl {
            void (*destroy)(wl_client*, wl_resource*);
            void (*set_shape)(wl_client*, wl_resource*, std::uint32_t, std::uint32_t);
        };
        static const DeviceImpl kImpl = {
            destroy_resource,
            [](wl_client*, wl_resource* device, std::uint32_t serial, std::uint32_t shape) {
                auto* owner = static_cast<FakeSeat*>(wl_resource_get_user_data(device));
                owner->last_shape_serial_.store(serial);
                owner->last_shape_.store(shape);
                owner->shape_calls_.fetch_add(1);
            }};
        wl_resource_set_implementation(resource, &kImpl, self, nullptr);
    }
#endif

    static void get_touch(wl_client* client, wl_resource* seat, std::uint32_t id) {
        auto* self = static_cast<FakeSeat*>(wl_resource_get_user_data(seat));
        wl_resource* resource =
            wl_resource_create(client, &wl_touch_interface, wl_resource_get_version(seat), id);
        static const struct wl_touch_interface kImpl = {destroy_resource};
        wl_resource_set_implementation(resource, &kImpl, self, [](wl_resource* destroyed) {
            auto* owner = static_cast<FakeSeat*>(wl_resource_get_user_data(destroyed));
            owner->touch_res_ = nullptr;
            owner->touch_ready_.store(false);
        });
        self->touch_res_ = resource;
        self->touch_ready_.store(true);
    }

    static void get_keyboard(wl_client* client, wl_resource* seat, std::uint32_t id) {
        auto* self = static_cast<FakeSeat*>(wl_resource_get_user_data(seat));
        wl_resource* resource =
            wl_resource_create(client, &wl_keyboard_interface, wl_resource_get_version(seat), id);
        static const struct wl_keyboard_interface kImpl = {destroy_resource};
        wl_resource_set_implementation(resource, &kImpl, self, [](wl_resource* destroyed) {
            auto* owner = static_cast<FakeSeat*>(wl_resource_get_user_data(destroyed));
            owner->keyboard_res_ = nullptr;
            owner->keyboard_ready_.store(false);
        });
        self->keyboard_res_ = resource;
        std::string keymap;
        {
            const std::lock_guard<std::mutex> lock(self->keymap_mutex_);
            keymap = self->keymap_;
        }
        int fds[2];
        if (!keymap.empty()) {
            send_keymap_fd(resource, keymap);
        } else if (pipe(fds) == 0) {
            // A real fd the client must close even when it does not read it (leak-checked).
            wl_resource_post_event(resource, WL_KEYBOARD_KEYMAP,
                                   static_cast<std::uint32_t>(WL_KEYBOARD_KEYMAP_FORMAT_NO_KEYMAP),
                                   fds[0], 0u);
            close(fds[0]);
            close(fds[1]);
        }
        wl_resource_post_event(resource, WL_KEYBOARD_REPEAT_INFO, self->repeat_rate_.load(),
                               self->repeat_delay_.load());
        self->keyboard_ready_.store(true);
    }

    wl_display* display_ = nullptr;
    wl_resource* surface_ = nullptr;
    wl_resource* seat_res_ = nullptr;
    wl_resource* pointer_res_ = nullptr;
    wl_resource* keyboard_res_ = nullptr;
    wl_resource* touch_res_ = nullptr;
    std::uint32_t caps_ = WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD;
    std::mutex keymap_mutex_;
    std::string keymap_;
    std::atomic<std::int32_t> repeat_rate_{25};
    std::atomic<std::int32_t> repeat_delay_{600};
    std::mutex commands_mutex_;
    std::deque<std::function<void()>> commands_;
    std::atomic<bool> pointer_ready_{false};
    std::atomic<bool> keyboard_ready_{false};
    std::atomic<bool> touch_ready_{false};
    std::atomic<int> shape_calls_{0};
    std::atomic<int> hide_calls_{0};
    std::atomic<std::uint32_t> last_shape_{0};
    std::atomic<std::uint32_t> last_shape_serial_{0};
    std::atomic<std::uint32_t> enter_serial_{0};
};

} // namespace fake_wayland
