// SPDX-License-Identifier: MIT

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif
#endif

#include "clipboard_internal.hpp"
#include "platform_common.hpp"
#include "system_event_queue.hpp"
#include "web_platform.hpp"

#include <algorithm>
#include <cmath>
#if defined(_WIN32)
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <poll.h>
#endif

namespace tessera::hal::web {

WebPlatform::WebPlatform(WebHostCallbacks callbacks, PlatformDesc desc)
    : callbacks_(callbacks),
      desc_(desc),
      events_(std::make_unique<detail::SystemEventQueue>()),
      clipboard_(detail::create_platform_clipboard()) {
    // The browser owns the loop: this platform is always host-pumped, whatever descriptor mode a
    // generic caller supplied (ADR-142 section 6, landing 2).
    desc_.mode = LoopMode::HostPumped;
}

WebPlatform::~WebPlatform() = default;

std::unique_ptr<Window> WebPlatform::create_window(const WindowDesc&) {
    return nullptr;
}

void WebPlatform::set_client(LoopClient* client) {
    client_ = client;
}

void WebPlatform::run() {
    // Host-pumped: the browser loop calls frame_callback (and pump), never run().
}

PumpResult WebPlatform::pump(double timeout_seconds) {
    // Never block a browser thread on an advisory timeout; the page's rAF timestamp is the clock.
    (void)timeout_seconds;
    scheduler_.begin_callback();
    const std::size_t dispatched = run_ready_sources();
    FrameDecision decision;
    double next_deadline = runtime::kNoDeadline;
    if (frame_fn_ != nullptr) {
        const WebFrameResult result = frame_fn_(frame_user_, frame_time_seconds_);
        next_deadline = result.timer_wait_seconds;
        decision = scheduler_.end_callback(result.tick, result.timer_wait_seconds);
    } else {
        bool again = false;
        if (client_ != nullptr) {
            for (std::size_t tick = 0; tick < kMaxTicksPerPump; ++tick) {
                again = client_->tick();
                if (!again) {
                    break;
                }
            }
            const double deadline = detail::sanitize_deadline(client_->next_deadline_seconds());
            next_deadline = again ? 0.0 : deadline;
        }
        runtime::RuntimeTick tick;
        tick.idle = !again && next_deadline > 0.0;
        decision = scheduler_.end_callback(tick, next_deadline);
    }
    finish_decision(decision);
    PumpResult result;
    result.events_dispatched = dispatched;
    result.next_deadline_seconds = next_deadline;
    return result;
}

bool WebPlatform::supports_infinite_wait() const noexcept {
    // There is no OS wait to park in: a settled page simply holds no callback.
    return false;
}

void WebPlatform::stop() noexcept {
    stop_.store(true, std::memory_order_release);
}

void WebPlatform::wake() noexcept {
    (void)notify_activity();
}

WakeHandle WebPlatform::wake_handle() const noexcept {
    return {};
}

SourceId WebPlatform::add_source(const EventSourceDesc& desc) {
    if (desc.on_ready == nullptr || (desc.fd < 0 && desc.os_handle == nullptr)) {
        return kInvalidSourceId;
    }
    for (SourceSlot& slot : sources_) {
        if (slot.id == kInvalidSourceId) {
            slot.desc = desc;
            slot.id = next_source_id_++;
            return slot.id;
        }
    }
    return kInvalidSourceId;
}

void WebPlatform::remove_source(SourceId id) noexcept {
    if (id == kInvalidSourceId) {
        return;
    }
    for (SourceSlot& slot : sources_) {
        if (slot.id == id) {
            slot = {};
            return;
        }
    }
}

std::size_t WebPlatform::displays(std::span<DisplayInfo>) const {
    return 0;
}

AppearancePreference WebPlatform::appearance() const noexcept {
    return assumed_appearance();
}

std::size_t WebPlatform::poll_system_events(std::span<SystemEvent> out) {
    return events_->poll(out);
}

bool WebPlatform::inject_system_event(SystemEvent event) {
    if (!events_->inject(event)) {
        return false;
    }
    wake();
    return true;
}

Clipboard& WebPlatform::clipboard() noexcept {
    return *clipboard_;
}

void WebPlatform::set_frame_step(WebFrameFn fn, void* user) {
    frame_fn_ = fn;
    frame_user_ = user;
}

void WebPlatform::frame_callback(double timestamp_ms) {
    frame_time_seconds_ = timestamp_ms / 1000.0;
    (void)pump(0.0);
}

bool WebPlatform::notify_activity() {
    if (!scheduler_.wake()) {
        return false;
    }
    return request_frame();
}

bool WebPlatform::set_visible(bool visible) {
    if (!scheduler_.set_visible(visible)) {
        return false;
    }
    return request_frame();
}

bool WebPlatform::request_frame() {
    if (callbacks_.request_frame == nullptr) {
        return false;
    }
    callbacks_.request_frame(callbacks_.user);
    return true;
}

void WebPlatform::finish_decision(const FrameDecision& decision) {
    if (decision.request_frame) {
        (void)request_frame();
    } else if (decision.wake_after_seconds < runtime::kNoDeadline &&
               callbacks_.wake_after != nullptr) {
        callbacks_.wake_after(callbacks_.user, decision.wake_after_seconds);
    }
}

std::size_t WebPlatform::run_ready_sources() noexcept {
    std::size_t ran = 0;
    for (SourceSlot& slot : sources_) {
        if (slot.id == kInvalidSourceId) {
            continue;
        }
#if defined(_WIN32)
        // The browser-hosted core has no POSIX descriptor to poll on Windows; an OS handle source
        // is checked non-blockingly.
        if (slot.desc.os_handle == nullptr ||
            WaitForSingleObject(static_cast<HANDLE>(slot.desc.os_handle), 0) != WAIT_OBJECT_0) {
            continue;
        }
        slot.desc.on_ready(slot.desc.user);
        ++ran;
#elif defined(__EMSCRIPTEN__)
        // Emscripten has no OS descriptor/handle wait; sources stay for host-driven platforms.
        (void)slot;
#else
        if (slot.desc.fd < 0) {
            continue;
        }
        pollfd descriptor{};
        descriptor.fd = slot.desc.fd;
        descriptor.events = POLLIN;
        if (::poll(&descriptor, 1, 0) > 0 &&
            (descriptor.revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
            slot.desc.on_ready(slot.desc.user);
            ++ran;
        }
#endif
    }
    return ran;
}

} // namespace tessera::hal::web

namespace tessera::hal {

#if !defined(__EMSCRIPTEN__)
// Emscripten defines the factory in `web_exports.cpp`, beside the page's JS callbacks, so the pure
// HAL library has no link edge back into the exports archive.
std::unique_ptr<Platform> make_web_platform(const PlatformDesc& desc) {
    return std::make_unique<web::WebPlatform>(web::WebHostCallbacks{}, desc);
}
#endif

} // namespace tessera::hal
