// SPDX-License-Identifier: MIT
//
// Makes the static-text selection bridge for one router (issue #1326 slice 2). Not a public
// header: only the app hosts that own the style provider, the paint metrics source and the
// clipboard may build one, which is exactly why the implementation lives in `tessera_app` - the
// library that links `tessera_paint` (the geometry), `tessera_text_edit` (the controller) and
// `tessera_hal_clipboard` together while `tessera_scene` (the router) stays downstream of none
// of them. The returned bridge borrows its state: the caller owns it and must clear the bridge
// from the router (and call `destroy_static_selection_bridge`) before the state dies - the same
// borrowed contract as `InputRouter::set_host_services`.
//
// `styles_slot` points at the host's provider slot (`&impl_->provider`), never at the provider
// object itself: AppHost replaces the SceneStyleProvider on every style-tree rebuild, so the
// object pointer would dangle while the slot stays valid for the host's lifetime. `metrics_slot`
// is the same shape for the lent paint metrics source (slice T4): a driver lends, clears and
// re-lends around text-stack generations through the slot, and the bridge re-reads it per use
// instead of capturing a source a device-loss rebuild may have freed. Null (the slot, or the
// value inside it) means the deterministic stub.

#pragma once

#include "tessera/hal/clipboard.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/scene/static_selection.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::ui {

[[nodiscard]] StaticSelectionBridge
make_static_selection_bridge(paint::StyleProvider* const* styles_slot,
                             const paint::PaintTextMetricsSource* const* metrics_slot,
                             hal::Clipboard* clipboard);

// Deletes the state behind `bridge` and resets it. The router must no longer hold the bridge.
void destroy_static_selection_bridge(StaticSelectionBridge& bridge);

// Steps drag-select autoscroll for one frame (issue #1326 tail): while a selection drag is held
// within an edge zone of its nearest scroll ancestor's viewport - or beyond it - the ancestor's
// offset moves by a rate proportional to the penetration (capped), and the selection endpoint is
// re-hit against the content that moved. Returns true when the offset moved, which is the host's
// cue to request another frame; a settled drag, a pointer in the middle, a scroller at its limit
// and a null bridge all return false and cost no scene work beyond the hit test. Allocation-free,
// UI-thread only, deterministic for a given dt sequence.
[[nodiscard]] bool step_static_selection_autoscroll(StaticSelectionBridge& bridge, Node& root,
                                                    double dt);

// The settled selection's revision (issue #1326 tail T3b): increments whenever the selection
// changes (pointer gestures, Ctrl+A, an AT-SPI caret/selection request, a revalidate clear). The
// window driver compares it to the revision it last published to accessibility, so a selection
// change republishes the semantics snapshot once and a static frame republishes nothing. Zero for
// a null bridge.
[[nodiscard]] std::uint64_t static_selection_epoch(const StaticSelectionBridge& bridge);

namespace detail {

// Test-only seam (issue #1326 slice 3a): runs a scope capture against `root` through the same
// collector the press path uses and returns the entries as (id, serial, text_bytes, block_before)
// tuples in document order, so tests can pin capture behaviour without reaching into BridgeState.
// The press-time capture itself is covered through the router (a candidate press leaves a
// snapshot the next capture replaces); this hook only makes the collector directly drivable.
struct ScopeProbeEntry {
    NodeId id = 0;
    std::uint32_t serial = 0;
    std::uint32_t text_bytes = 0;
    bool block_before = false;
};

// Captures with `bridge`'s style provider. Returns false (and an empty vector) when the collector
// refused (depth/entry caps, duplicate ids).
[[nodiscard]] bool capture_scope_for_test(const StaticSelectionBridge& bridge, const Node& root,
                                          std::vector<ScopeProbeEntry>& entries);

// Validates `offset` for the entry at `entry_index` of the probe capture against the live scene.
// `alive` is false for a gone node or a serial mismatch (a rebuilt node wearing the id);
// `clamped_offset` fits the node's live text length when alive.
struct ScopeProbeValidation {
    bool alive = false;
    std::size_t clamped_offset = 0;
};
[[nodiscard]] ScopeProbeValidation validate_scope_for_test(const StaticSelectionBridge& bridge,
                                                           const Node& root,
                                                           std::uint32_t entry_index,
                                                           std::size_t offset);

// Test-only seam (issue #1326 slice 3c): the bridge's extent publish counter, so a test can
// pin the fan-out gate ("unchanged endpoints do not republish") without a publish hook. The
// counter increments once per successful fan-out publish (Ctrl+A install, cross-node drag
// endpoint change, revalidate republish of a settled extent).
struct ExtentProbe {
    std::uint64_t publish_count = 0;
    // Diagnostic (slice 3c tests): the bridge's recorded press anchor + scope size, so a
    // failing cross-node test can say WHICH half of the drag path lost the endpoint.
    std::uint32_t press_entry = 0;
    std::size_t press_offset = 0;
    bool have_press_entry = false;
    std::size_t scope_entries = 0;
};
[[nodiscard]] ExtentProbe extent_probe_for_test(const StaticSelectionBridge& bridge);

// The bridge's live settled range (issue #1326 tail): unlike the router's cached plain range,
// this re-reads the controller/extent state, so a test can observe changes the router did not
// dispatch - the per-frame autoscroll endpoint in particular.
[[nodiscard]] StaticSelectionRange selection_for_test(const StaticSelectionBridge& bridge);

} // namespace detail

} // namespace tessera::ui
