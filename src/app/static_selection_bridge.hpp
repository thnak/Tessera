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

#pragma once

#include "tessera/hal/clipboard.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/scene/static_selection.hpp"

namespace tessera::ui {

[[nodiscard]] StaticSelectionBridge
make_static_selection_bridge(paint::StyleProvider* styles,
                             const paint::PaintTextMetricsSource* metrics,
                             hal::Clipboard* clipboard);

// Deletes the state behind `bridge` and resets it. The router must no longer hold the bridge.
void destroy_static_selection_bridge(StaticSelectionBridge& bridge);

} // namespace tessera::ui
