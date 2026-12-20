// SPDX-License-Identifier: MIT

// The bridge from an uncaught async-effect failure to the boundary model (issue #1524,
// docs/specs/error-boundaries-v1.md section 6, ADR-104 follow-up). `AsyncEffectHost` reports a
// failure nothing caught through `report_failure(effect, message)`; this route turns that value
// into `BoundaryTable::report_async`, so the owning boundary shows its fallback and calls onError.
//
// The sink has the same shape as `AsyncEffectHost::FailureSink`
// (`void(void*, std::string_view, std::string_view)`; the noexcept sink converts to the host's
// plain pointer), so a root installs it without this header depending on the app framework:
//
//     AsyncEffectFailureRoute route(table, boundary);
//     host.set_failure_sink(&AsyncEffectFailureRoute::sink, &route);
//
// It is a value route, not an exception path: the sink is `noexcept` (it runs inside
// `report_failure`), a removed boundary is dropped by `report_async`, and cancellation never
// reaches the host as a failure in the first place.

#pragma once

#include "tessera/ui/boundary/boundary.hpp"

#include <cstdint>
#include <string_view>

namespace tessera::ui::boundary {

class AsyncEffectFailureRoute {
public:
    // `table` and `owner` are borrowed; both must outlive the route and every effect that can
    // fail through it. `now_seconds` is the injected fixed-step time the report is stamped with.
    AsyncEffectFailureRoute(BoundaryTable& table, BoundaryId owner,
                            double now_seconds = 0.0) noexcept;

    // The sink installed on the host: `context` is the route itself.
    static void sink(void* context, std::string_view effect, std::string_view message) noexcept;

    // The loop tick's fixed-step time, so a report is stamped like any other boundary event.
    void set_now(double now_seconds) noexcept {
        now_seconds_ = now_seconds;
    }

    // Retarget the route (the root moved its effects under another boundary).
    void set_owner(BoundaryId owner) noexcept {
        owner_ = owner;
    }
    [[nodiscard]] BoundaryId owner() const noexcept {
        return owner_;
    }

private:
    void report(std::string_view effect, std::string_view message) noexcept;

    BoundaryTable& table_;
    BoundaryId owner_;
    double now_seconds_ = 0.0;
};

} // namespace tessera::ui::boundary
