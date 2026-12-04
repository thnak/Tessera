// SPDX-License-Identifier: MIT
//
// The zwp_text_input_v3 half of the fake Wayland compositor (harness/fake_wayland_compositor.hpp):
// the manager global, one text input, a record of what the client requested and commands that send
// enter/leave/preedit_string/commit_string/delete_surrounding_text/done. Requests are applied on
// `commit` like the real protocol (the client's state is double-buffered), so a test sees exactly
// what an input method would. libwayland-server is single-threaded: the test thread only queues
// closures and the compositor loop calls run_commands().
//
// The protocol interfaces are compiled into the window backend from the same XML (hidden
// visibility, which a static link permits), so the request tables here are hand-written like the
// xdg-shell ones.

#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <wayland-server.h>

extern "C" {
extern const struct wl_interface zwp_text_input_manager_v3_interface;
extern const struct wl_interface zwp_text_input_v3_interface;
}

namespace fake_wayland {

// What the client has committed so far (the compositor-side applied state).
struct TextInputObserved {
    bool enabled = false;
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::uint32_t hint = 99;
    std::uint32_t purpose = 99;
    int commits = 0;
    int enables = 0;
    int surrounding_requests = 0;
    // The surrounding text the client committed, with its byte cursor/anchor and change cause
    // (0 input method, 1 other; 99 none yet).
    std::string surrounding;
    std::int32_t cursor = -1;
    std::int32_t anchor = -1;
    std::uint32_t cause = 99;
};

class FakeTextInput {
public:
    explicit FakeTextInput(wl_display* display)
        : display_(display) {}

    void set_surface(wl_resource* surface) {
        surface_ = surface;
    }

    // The wl_global bind callback; `data` is the FakeTextInput.
    static void bind(wl_client* client, void* data, std::uint32_t version, std::uint32_t id) {
        wl_resource* resource = wl_resource_create(client, &zwp_text_input_manager_v3_interface,
                                                   static_cast<int>(version), id);
        struct ManagerImpl {
            void (*destroy)(wl_client*, wl_resource*);
            void (*get_text_input)(wl_client*, wl_resource*, std::uint32_t, wl_resource*);
        };
        static const ManagerImpl kImpl = {destroy_resource, &FakeTextInput::get_text_input};
        wl_resource_set_implementation(resource, &kImpl, data, nullptr);
    }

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

    [[nodiscard]] bool ready() const {
        return ready_.load();
    }
    [[nodiscard]] TextInputObserved observed() {
        const std::lock_guard<std::mutex> lock(observed_mutex_);
        return observed_;
    }

    void enter() {
        post([this] {
            if (resource_ != nullptr && surface_ != nullptr) {
                wl_resource_post_event(resource_, kEnter, surface_);
            }
        });
    }
    void leave() {
        post([this] {
            if (resource_ != nullptr && surface_ != nullptr) {
                wl_resource_post_event(resource_, kLeave, surface_);
            }
        });
    }
    // cursor_begin/end are byte offsets into `text`; -1 hides the caret. A null text is "no
    // pre-edit".
    void preedit_string(const char* text, std::int32_t begin, std::int32_t end) {
        std::string copy = text != nullptr ? text : "";
        const bool has_text = text != nullptr;
        post([this, copy, has_text, begin, end] {
            if (resource_ != nullptr) {
                wl_resource_post_event(resource_, kPreedit, has_text ? copy.c_str() : nullptr,
                                       begin, end);
            }
        });
    }
    void commit_string(const std::string& text) {
        post([this, text] {
            if (resource_ != nullptr) {
                wl_resource_post_event(resource_, kCommitString, text.c_str());
            }
        });
    }
    void delete_surrounding_text(std::uint32_t before, std::uint32_t after) {
        post([this, before, after] {
            if (resource_ != nullptr) {
                wl_resource_post_event(resource_, kDelete, before, after);
            }
        });
    }
    // done with the serial of the last commit the compositor received (the in-sync case).
    void done() {
        post([this] { send_done(static_cast<std::uint32_t>(commits_seen_)); });
    }
    void done_with_serial(std::uint32_t serial) {
        post([this, serial] { send_done(serial); });
    }

private:
    static constexpr std::uint32_t kEnter = 0;
    static constexpr std::uint32_t kLeave = 1;
    static constexpr std::uint32_t kPreedit = 2;
    static constexpr std::uint32_t kCommitString = 3;
    static constexpr std::uint32_t kDelete = 4;
    static constexpr std::uint32_t kDone = 5;

    static void destroy_resource(wl_client*, wl_resource* resource) {
        wl_resource_destroy(resource);
    }

    void send_done(std::uint32_t serial) {
        if (resource_ != nullptr) {
            wl_resource_post_event(resource_, kDone, serial);
        }
    }

    void post(std::function<void()> command) {
        const std::lock_guard<std::mutex> lock(commands_mutex_);
        commands_.push_back(std::move(command));
    }

    static FakeTextInput& self(wl_resource* resource) {
        return *static_cast<FakeTextInput*>(wl_resource_get_user_data(resource));
    }

    static void get_text_input(wl_client* client, wl_resource* manager, std::uint32_t id,
                               wl_resource*) {
        auto* owner = static_cast<FakeTextInput*>(wl_resource_get_user_data(manager));
        wl_resource* resource = wl_resource_create(client, &zwp_text_input_v3_interface,
                                                   wl_resource_get_version(manager), id);
        struct InputImpl {
            void (*destroy)(wl_client*, wl_resource*);
            void (*enable)(wl_client*, wl_resource*);
            void (*disable)(wl_client*, wl_resource*);
            void (*set_surrounding_text)(wl_client*, wl_resource*, const char*, std::int32_t,
                                         std::int32_t);
            void (*set_text_change_cause)(wl_client*, wl_resource*, std::uint32_t);
            void (*set_content_type)(wl_client*, wl_resource*, std::uint32_t, std::uint32_t);
            void (*set_cursor_rectangle)(wl_client*, wl_resource*, std::int32_t, std::int32_t,
                                         std::int32_t, std::int32_t);
            void (*commit)(wl_client*, wl_resource*);
        };
        static const InputImpl kImpl = {
            destroy_resource,
            [](wl_client*, wl_resource* r) {
                self(r).pending_enabled_ = true;
                self(r).pending_enable_seen_ = true;
            },
            [](wl_client*, wl_resource* r) { self(r).pending_enabled_ = false; },
            [](wl_client*, wl_resource* r, const char* text, std::int32_t cursor,
               std::int32_t anchor) {
                const std::lock_guard<std::mutex> lock(self(r).observed_mutex_);
                ++self(r).observed_.surrounding_requests;
                self(r).pending_surrounding_ = text;
                self(r).pending_cursor_ = cursor;
                self(r).pending_anchor_ = anchor;
            },
            [](wl_client*, wl_resource* r, std::uint32_t cause) { self(r).pending_cause_ = cause; },
            [](wl_client*, wl_resource* r, std::uint32_t hint, std::uint32_t purpose) {
                self(r).pending_hint_ = hint;
                self(r).pending_purpose_ = purpose;
            },
            [](wl_client*, wl_resource* r, std::int32_t x, std::int32_t y, std::int32_t w,
               std::int32_t h) {
                self(r).pending_rect_[0] = x;
                self(r).pending_rect_[1] = y;
                self(r).pending_rect_[2] = w;
                self(r).pending_rect_[3] = h;
            },
            &FakeTextInput::commit};
        wl_resource_set_implementation(resource, &kImpl, owner, [](wl_resource* destroyed) {
            auto* o = static_cast<FakeTextInput*>(wl_resource_get_user_data(destroyed));
            o->resource_ = nullptr;
            o->ready_.store(false);
        });
        owner->resource_ = resource;
        owner->ready_.store(true);
    }

    // Applies the double-buffered state: enable resets it (the client must resend), disable clears.
    static void commit(wl_client*, wl_resource* resource) {
        FakeTextInput& o = self(resource);
        ++o.commits_seen_;
        const std::lock_guard<std::mutex> lock(o.observed_mutex_);
        if (o.pending_enable_seen_) {
            ++o.observed_.enables;
            o.pending_enable_seen_ = false;
        }
        o.observed_.enabled = o.pending_enabled_;
        o.observed_.hint = o.pending_hint_;
        o.observed_.purpose = o.pending_purpose_;
        o.observed_.x = o.pending_rect_[0];
        o.observed_.y = o.pending_rect_[1];
        o.observed_.width = o.pending_rect_[2];
        o.observed_.height = o.pending_rect_[3];
        o.observed_.surrounding = o.pending_surrounding_;
        o.observed_.cursor = o.pending_cursor_;
        o.observed_.anchor = o.pending_anchor_;
        o.observed_.cause = o.pending_cause_;
        o.observed_.commits = o.commits_seen_;
    }

    [[maybe_unused]] wl_display* display_ = nullptr; // kept for the lifetime of the fake
    wl_resource* surface_ = nullptr;
    wl_resource* resource_ = nullptr;
    std::mutex commands_mutex_;
    std::deque<std::function<void()>> commands_;
    std::mutex observed_mutex_;
    TextInputObserved observed_;
    std::atomic<bool> ready_{false};
    // Compositor-thread state.
    int commits_seen_ = 0;
    bool pending_enabled_ = false;
    bool pending_enable_seen_ = false;
    std::uint32_t pending_hint_ = 99;
    std::uint32_t pending_purpose_ = 99;
    std::int32_t pending_rect_[4] = {0, 0, 0, 0};
    std::string pending_surrounding_;
    std::int32_t pending_cursor_ = -1;
    std::int32_t pending_anchor_ = -1;
    std::uint32_t pending_cause_ = 99;
};

} // namespace fake_wayland
