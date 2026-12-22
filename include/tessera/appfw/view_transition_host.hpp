// SPDX-License-Identifier: MIT
//
// `ViewTransitionHost`: how a compiled component starts a window-wide view transition from a
// handler (ADR-151, docs/specs/view-transitions-v1.md section 3.1). `startViewTransition(update,
// options)` lowers to a call of `start` on this service; the host runs `update` at the tick
// boundary the transition chooses, with the old image already captured, and animates to the state
// it produced. It is an implicit requirement of the component (like `TimerHost`), so the
// composition root provides one and startup validation names a component that needs it.
//
// A host that cannot animate (a headless harness, the designer preview) still honors the contract
// that matters for correctness: the update runs exactly once. `ImmediateViewTransitionHost` is that
// host.

#pragma once

#include "tessera/appfw/service_id.hpp"
#include "tessera/ui/animation/view_transition_spec.hpp"

#include <functional>
#include <memory>
#include <utility>

namespace tessera::appfw {

class ViewTransitionHost {
public:
    static constexpr ServiceId kServiceId = service_id("tessera.view_transitions");

    virtual ~ViewTransitionHost() = default;

    // Runs `update` inside a transition described by `spec`. The update runs once: now, at the next
    // tick boundary, or (when the transition is skipped) at once without animation. The component
    // guards its update with a `ViewTransitionScope`, so running it after the unmount is harmless.
    virtual void start(std::function<void()> update,
                       const ui::animation::ViewTransitionSpec& spec) = 0;
};

// Ties the updates a component handed to a host to that component. The host runs an update at a
// later tick boundary, and the component may be unmounted or destroyed before it: a guarded update
// then does nothing, because the state it would write is gone. A generated component owns one scope
// and cancels it in `unmount()`; the destructor covers a component dropped without one. UI thread
// only.
class ViewTransitionScope {
public:
    ViewTransitionScope() = default;
    ~ViewTransitionScope() = default;
    // An update captures its owner's address, so a copied or moved owner starts with no updates.
    ViewTransitionScope(const ViewTransitionScope&) noexcept {}
    ViewTransitionScope& operator=(const ViewTransitionScope&) noexcept {
        return *this;
    }

    [[nodiscard]] std::function<void()> guard(std::function<void()> update) {
        if (alive_ == nullptr) {
            alive_ = std::make_shared<char>();
        }
        return [alive = std::weak_ptr<char>(alive_), update = std::move(update)] {
            // Held for the whole call: the update may unmount its own component.
            if (const std::shared_ptr<char> held = alive.lock(); held != nullptr && update) {
                update();
            }
        };
    }

    // Every update guarded so far becomes a no-op. A later `guard` starts afresh (a remount).
    void cancel() noexcept {
        alive_.reset();
    }

private:
    std::shared_ptr<char> alive_; // allocated by the first transition, not by every component
};

// Applies the update immediately and animates nothing.
class ImmediateViewTransitionHost final : public ViewTransitionHost {
public:
    void start(std::function<void()> update, const ui::animation::ViewTransitionSpec&) override {
        if (update) {
            update();
        }
        ++starts_;
    }
    [[nodiscard]] unsigned starts() const noexcept {
        return starts_;
    }

private:
    unsigned starts_ = 0;
};

} // namespace tessera::appfw
