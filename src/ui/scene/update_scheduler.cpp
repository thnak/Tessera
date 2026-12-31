// SPDX-License-Identifier: MIT

#include "tessera/ui/responsive/environment_set.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <algorithm>
#include <cassert>

namespace tessera::ui {

void UpdateTicket::schedule() {
    if (scheduler_ != nullptr) {
        scheduler_->mark(*this);
    } else {
        queued_ = true;
    }
}

void UpdateTicket::after_flush(UpdateFn fn) {
    if (scheduler_ != nullptr && fn != nullptr) {
        scheduler_->defer(*this, fn);
    }
}

UpdateScheduler::UpdateScheduler(std::uint32_t max_passes)
    : max_passes_(std::max<std::uint32_t>(max_passes, 1)) {}

void UpdateScheduler::set_wake(WakeFn wake, void* context) {
    wake_ = wake;
    wake_context_ = context;
}

void UpdateScheduler::reserve(std::size_t components) {
    tickets_.reserve(components);
}

bool UpdateScheduler::on_owner_thread() const {
    return std::this_thread::get_id() == owner_;
}

void UpdateScheduler::attach(UpdateTicket& ticket) {
    assert(on_owner_thread() && "UpdateScheduler::attach must run on the UI thread");
    if (ticket.scheduler_ == this) {
        return;
    }
    // A mark held while detached (`schedule`).
    const bool held = ticket.scheduler_ == nullptr && ticket.queued_;
    if (ticket.scheduler_ != nullptr) {
        ticket.scheduler_->detach(ticket);
    }
    ticket.scheduler_ = this;
    ticket.queued_ = false;
    ticket.order_ = next_order_++;
    ticket.slot_ = static_cast<std::uint32_t>(tickets_.size());
    tickets_.push_back(&ticket);
    lists_stale_ = true;
    if (reduced_motion_ && ticket.motion != nullptr) {
        ticket.motion(ticket.context, true);
    }
    if (held) {
        mark(ticket);
    }
}

void UpdateScheduler::detach(UpdateTicket& ticket) {
    assert(on_owner_thread() && "UpdateScheduler::detach must run on the UI thread");
    if (ticket.scheduler_ != this) {
        return;
    }
    ticket.scheduler_ = nullptr;
    ticket.queued_ = false;
    for (Deferred& deferred : deferred_) {
        if (deferred.ticket == &ticket) {
            deferred.ticket = nullptr;
        }
    }
    // Attach order is the parent-before-child flush order, so a detach leaves a null hole and the
    // vector is compacted in one pass later (tearing down a 3,000-row page used to erase from the
    // middle of a 3,000-entry vector 3,000 times).
    lists_stale_ = true;
    if (ticket.slot_ < tickets_.size() && tickets_[ticket.slot_] == &ticket) {
        tickets_[ticket.slot_] = nullptr;
        ++holes_;
        return;
    }
    const auto found = std::find(tickets_.begin(), tickets_.end(), &ticket);
    if (found != tickets_.end()) {
        *found = nullptr;
        ++holes_;
    }
}

void UpdateScheduler::compact() {
    if (holes_ == 0) {
        return;
    }
    std::erase(tickets_, nullptr);
    for (std::size_t i = 0; i < tickets_.size(); ++i) {
        tickets_[i]->slot_ = static_cast<std::uint32_t>(i);
    }
    holes_ = 0;
}

void UpdateScheduler::refresh_lists() {
    if (!lists_stale_ || flushing_) {
        return;
    }
    compact();
    tick_list_.clear();
    sync_list_.clear();
    idle_list_.clear();
    presence_list_.clear();
    for (UpdateTicket* ticket : tickets_) {
        if (ticket->tick != nullptr) {
            tick_list_.push_back(ticket);
        }
        if (ticket->sync != nullptr) {
            sync_list_.push_back(ticket);
        }
        if (ticket->idle != nullptr) {
            idle_list_.push_back(ticket);
        }
        if (ticket->presence != nullptr) {
            presence_list_.push_back(ticket);
        }
    }
    lists_stale_ = false;
}

void UpdateScheduler::mark(UpdateTicket& ticket) {
    // Cross-thread state changes must arrive through the completion queue and be applied on the
    // UI thread; failing loudly here beats a silent race on component state.
    assert(on_owner_thread() && "state setter called off the UI thread; post a completion instead");
    if (ticket.queued_) {
        return;
    }
    ticket.queued_ = true;
    const bool edge = !pending_ && !flushing_;
    // A ticket still ahead of the running one is visited later in this very pass, so marking it
    // costs no extra pass (a parent scheduling its child). Anything at or behind the running ticket
    // needs another pass.
    const bool runs_this_pass = flushing_ && ticket.order_ > running_order_;
    if (!runs_this_pass) {
        pending_ = true;
    }
    if (edge && wake_ != nullptr) {
        wake_(wake_context_);
    }
}

void UpdateScheduler::defer(UpdateTicket& ticket, UpdateTicket::UpdateFn fn) {
    assert(on_owner_thread() && "UpdateTicket::after_flush must run on the UI thread");
    for (const Deferred& deferred : deferred_) {
        if (deferred.ticket == &ticket && deferred.fn == fn) {
            return;
        }
    }
    deferred_.push_back(Deferred{&ticket, fn});
    if (flushing_) {
        return; // the running flush gets to it
    }
    const bool edge = !pending_;
    pending_ = true;
    if (edge && wake_ != nullptr) {
        wake_(wake_context_);
    }
}

void UpdateScheduler::run_deferred() {
    // No ticket is running, so anything marked here waits for the next flush.
    running_order_ = next_order_;
    // Index loop: a callback may detach a ticket (nulls its entry) or ask again (appends).
    const std::size_t count = deferred_.size();
    for (std::size_t i = 0; i < count; ++i) {
        const Deferred deferred = deferred_[i];
        if (deferred.ticket != nullptr) {
            deferred.fn(deferred.ticket->context);
        }
    }
    deferred_.erase(deferred_.begin(), deferred_.begin() + static_cast<std::ptrdiff_t>(count));
}

void UpdateScheduler::set_reduced_motion(bool reduced) {
    assert(on_owner_thread() && "UpdateScheduler::set_reduced_motion must run on the UI thread");
    if (reduced_motion_ == reduced) {
        return;
    }
    reduced_motion_ = reduced;
    for (std::size_t i = 0; i < tickets_.size(); ++i) {
        const UpdateTicket* ticket = tickets_[i];
        if (ticket != nullptr && ticket->motion != nullptr) {
            ticket->motion(ticket->context, reduced);
        }
    }
}

bool UpdateScheduler::tick(double dt) {
    assert(on_owner_thread() && "UpdateScheduler::tick must run on the UI thread");
    if (!(dt >= 0.0) || flushing_) {
        return false;
    }
    bool animating = false;
    refresh_lists();
    // Index loop, like flush(): a tick may schedule its owner but never attaches or detaches (one
    // that did leaves the lists stale, and the loop stops rather than read a dead ticket).
    for (std::size_t i = 0; i < tick_list_.size() && !lists_stale_; ++i) {
        const UpdateTicket* ticket = tick_list_[i];
        animating = ticket->tick(ticket->context, dt) || animating;
    }
    if (animating && wake_ != nullptr) {
        wake_(wake_context_);
    }
    return animating;
}

bool UpdateScheduler::tick_presence(double dt, bool style_synced) {
    assert(on_owner_thread() && "UpdateScheduler::tick_presence must run on the UI thread");
    if (!(dt >= 0.0) || flushing_) {
        return false;
    }
    bool changed = false;
    refresh_lists();
    for (std::size_t i = 0; i < presence_list_.size() && !lists_stale_; ++i) {
        const UpdateTicket* ticket = presence_list_[i];
        changed = ticket->presence(ticket->context, dt, style_synced) || changed;
    }
    return changed;
}

bool UpdateScheduler::sync_layout() {
    assert(on_owner_thread() && "UpdateScheduler::sync_layout must run on the UI thread");
    bool changed = false;
    refresh_lists();
    // Index loop, like tick(): a sync never attaches or detaches a ticket.
    for (std::size_t i = 0; i < sync_list_.size() && !lists_stale_; ++i) {
        const UpdateTicket* ticket = sync_list_[i];
        changed = ticket->sync(ticket->context) || changed;
    }
    return changed;
}

bool UpdateScheduler::run_idle() {
    assert(on_owner_thread() && "UpdateScheduler::run_idle must run on the UI thread");
    refresh_lists();
    // Index loop: the unit may attach tickets (a branch built late attaches its instance), which
    // makes the list stale, so nothing is held across the call and the loop ends right after it.
    for (std::size_t i = 0; i < idle_list_.size() && !lists_stale_; ++i) {
        UpdateTicket* ticket = idle_list_[i];
        if (ticket->idle(ticket->context)) {
            return true;
        }
    }
    return false;
}

UpdateFlushStats UpdateScheduler::flush() {
    assert(on_owner_thread() && "UpdateScheduler::flush must run on the UI thread");
    UpdateFlushStats stats;
    if (!pending_ || flushing_) {
        return stats;
    }
    flushing_ = true;
    while (pending_ && stats.passes < max_passes_) {
        pending_ = false;
        ++stats.passes;
        // Index loop: an update may attach a child (push_back) or detach one (null hole).
        for (std::size_t i = 0; i < tickets_.size(); ++i) {
            UpdateTicket* ticket = tickets_[i];
            if (ticket == nullptr || !ticket->queued_) {
                continue;
            }
            ticket->queued_ = false;
            if (ticket->update != nullptr) {
                running_order_ = ticket->order_;
                ticket->update(ticket->context);
                ++stats.updated;
            }
        }
        running_order_ = 0;
    }
    const bool settled = !pending_;
    if (settled && !deferred_.empty()) {
        run_deferred();
        running_order_ = 0;
    }
    flushing_ = false;
    compact();
    if (settled && pending_ && wake_ != nullptr) {
        wake_(wake_context_);
    }
    if (!settled) {
        // Still dirty after the budget: keep the queued marks for the next flush and ask for
        // another frame so the cycle surfaces in metrics instead of spinning this tick.
        stats.pass_limit_hit = true;
        ++pass_limit_hits_;
        if (wake_ != nullptr) {
            wake_(wake_context_);
        }
    }
    total_.updated += stats.updated;
    total_.passes += stats.passes;
    total_.pass_limit_hit = total_.pass_limit_hit || stats.pass_limit_hit;
    return stats;
}

const std::shared_ptr<responsive::EnvironmentSet>& UpdateScheduler::environment() {
    if (environment_ == nullptr) {
        environment_ = std::make_shared<responsive::EnvironmentSet>();
    }
    return environment_;
}

} // namespace tessera::ui
