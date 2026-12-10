// SPDX-License-Identifier: MIT

#include "tessera/appfw/async_effect_host.hpp"

#include <utility>

namespace tessera::appfw {

AsyncEffectHost::AsyncEffectHost(TaskScope& scope, runtime::Clock& clock,
                                 runtime::TimerQueue& timers,
                                 runtime::CompletionQueue& completions) noexcept
    : scope_(&scope),
      clock_(&clock),
      timers_(&timers),
      completions_(&completions) {}

runtime::TaskContext AsyncEffectHost::begin(AsyncEffectSlot& slot) {
    cancel(slot);
    // The run's token is linked to the scope's, so closing the scope cancels it too, and it is a
    // token of its own, so cancelling this effect leaves every other child of the scope alone.
    const runtime::CancellationToken parent = scope_->context().token;
    slot.run = runtime::CancellationSource::linked(parent);
    slot.started = true;
    slot.running = true;
    ++slot.generation;
    runtime::TaskContext context = scope_->context();
    context.queue = completions_;
    context.token = slot.run.token();
    context.clock = clock_;
    context.timers = timers_;
    return context;
}

bool AsyncEffectHost::spawn(runtime::Task<void> task) {
    if (!scope_->spawn(std::move(task))) {
        ++refused_;
        return false;
    }
    ++started_;
    return true;
}

void AsyncEffectHost::report_failure(std::string_view effect, std::string_view message) noexcept {
    ++failures_;
    // Bounded: a failing effect that re-runs every frame cannot grow this.
    constexpr std::size_t kMaxFailureText = 256;
    try {
        last_failure_.assign(message.substr(0, kMaxFailureText));
    } catch (...) {
        last_failure_.clear();
    }
    if (sink_ != nullptr) {
        sink_(sink_context_, effect, message);
    }
}

void AsyncEffectHost::refuse(AsyncEffectSlot& slot, std::string_view site) noexcept {
    cancel(slot);
    report_failure(site, "Budget: the task scope refused the run");
}

void AsyncEffectHost::cancel(AsyncEffectSlot& slot) noexcept {
    slot.running = false;
    if (!slot.started) {
        return;
    }
    slot.run.cancel(runtime::CancelReason::Requested);
    // A fresh, unlinked source frees the link on the scope's token now rather than at the next run.
    slot.run = runtime::CancellationSource();
    slot.started = false;
}

} // namespace tessera::appfw
