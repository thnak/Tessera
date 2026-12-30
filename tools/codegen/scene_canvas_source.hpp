// SPDX-License-Identifier: MIT

#pragma once

#include "scene_host.hpp"
#include "tessera/hal/fold_posture.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/ui/style/query/media_query.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <memory>
#include <string_view>

// What a `CanvasSceneSession` is started from (scene_canvas_session.hpp).
namespace tessera::compiler::codegen::cli {

namespace text = tessera::ui::text;

// What a session is started from. `width`/`height` are the **logical** viewport the layout engine
// sizes the tree to, which is also the coordinate space pointer events arrive in: the page derives
// them from its CSS box and never hands this layer a device pixel ratio.
//
// **The viewport and the posture are layout inputs, not part of the source's identity** (issue
// #436): `start()` lays a FRESH evaluation out at them but does not compare them when it reuses a
// running one; `set_viewport()` and `set_posture()` re-lay the running tree out in place, keeping
// hover, focus and the state cells across a device, orientation or posture change.
struct CanvasSessionSource {
    // The single-file form, for a caller that has one source and (optionally) one stylesheet: a
    // project of one (`start(const CanvasSessionSource&)`). The stylesheet is a project file and
    // applies only when the source imports it (issue #390's "replace, never mix" rule, with the
    // sheets the program imports). A whole project goes through `start(project, source)`, which
    // does not read these four fields.
    std::string_view text;
    std::string_view file;
    std::string_view stylesheet;
    std::string_view stylesheet_file = "ui/Preview.css";
    std::string_view component;
    // The project salt the ids are hashed with; it must be the one the snapshot view uses, or the
    // canvas and the diagnostics pane would name one node by two different numbers.
    std::string_view salt = "preview";
    float width = 320.0f;
    float height = 240.0f;
    float dpi_scale = 1.0f;
    tessera::hal::FoldPosture posture = tessera::hal::FoldPosture::None;
    // The simulated skin's safe area (issue #171's skins slice): the insets a device would report
    // as `WindowMetrics::insets` and the cutout rectangles it would report as
    // `WindowMetrics::cutouts`. They are LAYOUT INPUTS like the size and the posture, not part of
    // the source's identity, so a skin change re-lays the running tree out in place
    // (`set_viewport`) and keeps hover, focus and the state cells. Zero/empty is the desktop answer
    // and the pre-#171 behaviour.
    tessera::hal::WindowInsets insets;
    tessera::hal::CutoutInfo cutouts;
    // The face the layout measures text with, or null for the deterministic stub. The session does
    // **not** own it: the device-backed stack belongs to whoever painted the last frame (the Wasm
    // entry, or a test), so the session stores the measurer `start()` was given and reuses it when
    // a Run re-evaluates. A font arriving later therefore needs a new `start()` - which is what the
    // page's `tessera_canvas_set_font` does when it arrives before the first Run.
    std::shared_ptr<const text::TextMeasurer> measurer;
    // The program around the tree (scene_host.hpp), or null. NOT owned.
    PreviewHost* host = nullptr;
    // What `@media (prefers-color-scheme)` answers. Part of a Run's identity, unlike the viewport.
    tessera::ui::style::ColorScheme color_scheme = tessera::ui::style::ColorScheme::Light;
};

} // namespace tessera::compiler::codegen::cli
