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
#include <utility>

namespace tessera::appfw {

class ViewTransitionHost {
public:
    static constexpr ServiceId kServiceId = service_id("tessera.view_transitions");

    virtual ~ViewTransitionHost() = default;

    // Runs `update` inside a transition described by `spec`. The update runs once: now, at the next
    // tick boundary, or (when the transition is skipped) at once without animation.
    virtual void start(std::function<void()> update,
                       const ui::animation::ViewTransitionSpec& spec) = 0;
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
