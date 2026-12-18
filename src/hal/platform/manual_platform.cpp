// SPDX-License-Identifier: MIT

#include "tessera/hal/manual_platform.hpp"
#include "tessera/hal/timer/steady_time.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace tessera::hal {

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();
// An unbounded park is a loop of long bounded waits: the manual wake's wait is bounded by contract.
constexpr double kBlockSliceSeconds = 3600.0;

[[nodiscard]] double sanitize_deadline(double seconds) noexcept {
    return seconds > 0.0 ? seconds : 0.0; // negative and NaN mean "due now"
}

} // namespace

ManualPlatform::ManualPlatform(runtime::ManualClock& clock, PlatformDesc desc)
    : clock_(&clock),
      desc_(desc),
      wake_(create_manual_wake_source()) {}

ManualPlatform::ManualPlatform(PlatformDesc desc)
    : owned_clock_(std::make_unique<runtime::ManualClock>()),
      clock_(owned_clock_.get()),
      desc_(desc),
      wake_(create_manual_wake_source()) {}

ManualPlatform::~ManualPlatform() = default;

void ManualPlatform::set_window_factory(WindowFactory factory) {
    window_factory_ = std::move(factory);
}

std::unique_ptr<Window> ManualPlatform::create_window(const WindowDesc& desc) {
    return window_factory_ ? window_factory_(desc) : nullptr;
}

void ManualPlatform::set_client(LoopClient* client) {
    client_ = client;
}

void ManualPlatform::park(double wait_seconds) {
    // Anything already pending (a wake, a signalled source, an injected event) ends the wait before
    // it starts, so a signal that raced the park is never lost.
    if (wake_->wait_until(0.0)) {
        return;
    }
    if (std::isfinite(wait_seconds)) {
        clock_->advance(wait_seconds);
        return;
    }
    while (!wake_->wait_until(hal::steady_now_seconds() + kBlockSliceSeconds)) {
    }
}

std::size_t ManualPlatform::run_ready_sources() noexcept {
    std::size_t ran = 0;
    for (Source& source : sources_) {
        if (source.id != kInvalidSourceId && source.signalled.exchange(false)) {
            source.desc.on_ready(source.desc.user);
            ++ran;
        }
    }
    return ran;
}

PumpResult ManualPlatform::pump(double timeout_seconds) {
    const double timeout = sanitize_deadline(timeout_seconds);
    const double client_deadline =
        client_ != nullptr ? sanitize_deadline(client_->next_deadline_seconds()) : kInfinity;
    const double wait = std::min(timeout, client_deadline);
    if (wait > 0.0) {
        park(wait);
    }
    wake_->drain();

    PumpResult result;
    result.events_dispatched = run_ready_sources();

    bool again = false;
    if (client_ != nullptr) {
        for (std::size_t ticks = 0; ticks < kMaxTicksPerPump; ++ticks) {
            ++tick_count_;
            again = client_->tick();
            if (!again) {
                break;
            }
        }
    }
    if (again) {
        result.next_deadline_seconds = 0.0;
    } else {
        result.next_deadline_seconds =
            client_ != nullptr ? sanitize_deadline(client_->next_deadline_seconds()) : kInfinity;
    }
    return result;
}

void ManualPlatform::run() {
    if (desc_.mode != LoopMode::Owned) {
        return;
    }
    while (!stop_.load(std::memory_order_acquire)) {
        (void)pump(kInfinity);
    }
    stop_.store(false, std::memory_order_release);
}

void ManualPlatform::stop() noexcept {
    stop_.store(true, std::memory_order_release);
    wake_->wake();
}

void ManualPlatform::wake() noexcept {
    wake_->wake();
}

WakeHandle ManualPlatform::wake_handle() const noexcept {
    return WakeHandle{wake_->file_descriptor(), wake_->os_event()};
}

SourceId ManualPlatform::add_source(const EventSourceDesc& desc) {
    if (desc.on_ready == nullptr || (desc.fd < 0 && desc.os_handle == nullptr)) {
        return kInvalidSourceId;
    }
    for (Source& source : sources_) {
        if (source.id == kInvalidSourceId) {
            source.desc = desc;
            source.signalled.store(false);
            source.id = next_source_id_++;
            return source.id;
        }
    }
    return kInvalidSourceId;
}

void ManualPlatform::remove_source(SourceId id) noexcept {
    if (id == kInvalidSourceId) {
        return;
    }
    for (Source& source : sources_) {
        if (source.id == id) {
            source.id = kInvalidSourceId;
            source.desc = {};
            source.signalled.store(false);
            return;
        }
    }
}

void ManualPlatform::signal_source(SourceId id) noexcept {
    for (Source& source : sources_) {
        if (id != kInvalidSourceId && source.id == id) {
            source.signalled.store(true);
            wake_->wake();
            return;
        }
    }
}

std::size_t ManualPlatform::displays(std::span<DisplayInfo> out) const {
    const std::size_t count = std::min(out.size(), display_count_);
    std::copy_n(displays_.begin(), count, out.begin());
    return count;
}

AppearancePreference ManualPlatform::appearance() const noexcept {
    return appearance_;
}

void ManualPlatform::set_displays(std::span<const DisplayInfo> displays) noexcept {
    display_count_ = std::min(displays.size(), displays_.size());
    std::copy_n(displays.begin(), display_count_, displays_.begin());
}

void ManualPlatform::set_appearance(const AppearancePreference& appearance) noexcept {
    appearance_ = appearance;
}

bool ManualPlatform::inject_system_event(SystemEvent event) noexcept {
    {
        const std::lock_guard<std::mutex> lock(events_mutex_);
        if (!system_event_type_is_valid(event.type)) {
            ++rejected_events_;
            return false;
        }
        if (event.sequence == 0) {
            event.sequence = sequence_.next();
        } else if (os_event_sequence_is_stale(event.sequence, sequence_.newest())) {
            ++rejected_events_;
            return false;
        } else {
            sequence_.value = event.sequence;
        }
        if (event_count_ == events_.size()) {
            event_head_ = (event_head_ + 1) % events_.size();
            --event_count_;
            ++dropped_events_;
        }
        events_[(event_head_ + event_count_) % events_.size()] = event;
        ++event_count_;
    }
    wake_->wake();
    return true;
}

std::size_t ManualPlatform::poll_system_events(std::span<SystemEvent> out) {
    std::array<SystemEvent, kMaxSystemEvents> raw{};
    std::array<SystemEvent, kMaxSystemEvents> ordered{};
    const std::lock_guard<std::mutex> lock(events_mutex_);
    for (std::size_t index = 0; index < event_count_; ++index) {
        raw[index] = events_[(event_head_ + index) % events_.size()];
    }
    const std::size_t available =
        coalesce_system_events(std::span<const SystemEvent>(raw.data(), event_count_), ordered);
    const std::size_t delivered = std::min(available, out.size());
    std::copy_n(ordered.begin(), delivered, out.begin());
    // What did not fit stays queued, already ordered and coalesced, for the next poll.
    event_head_ = 0;
    event_count_ = available - delivered;
    std::copy(ordered.begin() + static_cast<std::ptrdiff_t>(delivered),
              ordered.begin() + static_cast<std::ptrdiff_t>(available), events_.begin());
    return delivered;
}

std::size_t ManualPlatform::dropped_system_events() const noexcept {
    const std::lock_guard<std::mutex> lock(events_mutex_);
    return dropped_events_;
}

std::size_t ManualPlatform::rejected_system_events() const noexcept {
    const std::lock_guard<std::mutex> lock(events_mutex_);
    return rejected_events_;
}

} // namespace tessera::hal
