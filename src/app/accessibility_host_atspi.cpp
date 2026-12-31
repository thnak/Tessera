// SPDX-License-Identifier: MIT
//
// The Linux half of the WindowHost accessibility controller (issue #186): an in-tree AT-SPI2 bridge
// plus its handshake/pump session. Everything here is platform-neutral C++ (the D-Bus client is
// hand-rolled, no libatspi/glib), so the same translation unit compiles and is tested on Windows
// against the loopback transport fixture.
//
// Threading (ADR-021): `AtspiSession::start()` spawns exactly one worker thread that owns all bus
// I/O. The UI thread must never pump: it only polls the session's atomic phase and copies bounded
// snapshots/actions through the bridge's existing mutex-protected seams. That is why this file has
// no `pump`/`pump_sync` call on the tick path at all - the worker pumps, and a handshake failure
// simply appears as `SessionPhase::Failed` on a later tick, which turns accessibility off.

#include "accessibility_host_impl.hpp"
#include "tessera/hal/platform.hpp"

#include <array>
#include <utility>

namespace tessera::app {
namespace {

namespace a11y = tessera::ui::a11y;

} // namespace

bool AccessibilityHost::Impl::start_atspi() {
    status.backend = AccessibilityBackend::Atspi;
    a11y::BridgeConfig bridge_config;
    if (!config.application_name.empty()) {
        bridge_config.application_name = config.application_name;
    }
    bridge = std::make_unique<a11y::AtspiBridge>(std::move(bridge_config));
    if (!config.create_atspi) {
        config.create_atspi = [](a11y::AtspiBridge& target) {
            return std::make_unique<a11y::AtspiSession>(target,
                                                        a11y::session_config_from_environment());
        };
    }
    bridge->set_demand_driven(config.lazy_tree);
    // The window driver parks without a deadline when nothing changes; the bridge thread has to
    // end that wait for its requests to be served.
    bridge->set_ui_wake([target = platform] { target->wake(); });
    session = config.create_atspi(*bridge);
    if (session == nullptr) {
        disable("atspi", "no AT-SPI transport on this build");
        return false;
    }
    status.enabled = true;
    dirty = true;
    // A lazy tree registers on the first tick, after one build: the registry announces the
    // application as soon as it registers, and whoever asks then must find a root.
    return config.lazy_tree || start_atspi_session();
}

bool AccessibilityHost::Impl::start_atspi_session() {
    // Non-blocking: this only spawns the worker thread. The handshake itself runs on that thread;
    // a failure is observed by a later tick() through the session's phase, never by waiting here.
    const auto started = session->start();
    if (!started) {
        const std::string reason(to_string(started.error()));
        disable("atspi", reason);
        return false;
    }
    session_started = true;
    return true;
}

bool AccessibilityHost::Impl::tick_atspi() {
    if (bridge == nullptr || session == nullptr) {
        return false;
    }
    // The handshake and the connection are the worker's: report a terminal phase as one diagnostic
    // and turn accessibility off. A `Closed` session (the registry went away) is the same outcome -
    // there is no reconnect in this slice, and the window must stay functional either way.
    const a11y::SessionPhase phase = session->phase();
    if (phase == a11y::SessionPhase::Failed) {
        disable("atspi", a11y::to_string(session->error()));
        return false;
    }
    if (phase == a11y::SessionPhase::Closed) {
        disable("atspi", "session closed");
        return false;
    }

    bool published = false;
    // `dirty` stays set while nobody has asked: the first client call finds it and the tree is
    // built on the next tick.
    if (dirty && session_started && !bridge->demanded()) {
        bridge->mark_stale();
    }
    if (dirty && (!session_started || bridge->demanded())) {
        // Build on the UI thread; the bridge copies the bounded tree into its own retained buffer
        // under a short mutex and the worker serves it on the accessibility bus.
        try {
            build(snapshot);
        } catch (...) {
            // Boundary: an untrusted snapshot source. Keep the previous tree published and stay
            // dirty so a later tick retries; report it as a value (zero publishes this tick).
            ++status.failed_builds;
            return false;
        }
        bridge->publish(snapshot);
        status.nodes = snapshot.nodes.size();
        ++status.publishes;
        dirty = false;
        published = true;
    }
    if (!session_started && !start_atspi_session()) {
        return false;
    }

    // Tick-boundary action drain, bounded per tick: assistive technology validates and queues the
    // request; the window driver executes it here, on the UI thread, in arrival order.
    std::array<a11y::ActionRequest, a11y::kMaxPendingActions> batch{};
    const std::size_t taken = bridge->take_actions(batch);
    if (taken > 0) {
        for (std::size_t index = 0; index < taken; ++index) {
            AccessibilityAction action;
            if (batch[index].selection != a11y::TextSelectionRequest::None) {
                // A caret/selection move (issue #1326 tail T3b): the bridge already converted the
                // client's code points to bytes, so this only resolves the node index to a scene
                // id. A stale index drops the request, exactly like an action.
                if (batch[index].node < snapshot.nodes.size()) {
                    action.node = snapshot.nodes[batch[index].node].id;
                    action.selection = batch[index].selection == a11y::TextSelectionRequest::Caret
                                           ? AccessibilitySelectionRequest::Caret
                                           : AccessibilitySelectionRequest::Range;
                    action.selection_start = batch[index].selection_start;
                    action.selection_end = batch[index].selection_end;
                }
            } else {
                // AT-SPI carries a `SetValue` payload outside the request struct (it is a D-Bus
                // string the bridge consumes when it queues), so this path has no text to
                // forward. Passing an empty view keeps the contract honest rather than pretending
                // the platform sent one.
                map_action(batch[index].node, batch[index].action, {}, action);
            }
            if (action.node != 0) {
                apply_actions(std::span<const AccessibilityAction>(&action, 1));
                ++status.actions;
                // The action changed the scene after this iteration decided what to draw.
                platform->wake();
            }
        }
    }
    return published;
}

} // namespace tessera::app
