// SPDX-License-Identifier: MIT

#pragma once

#include "scene_host.hpp"
#include "scene_layout.hpp"
#include "scene_override.hpp"
#include "scene_state.hpp"
#include "scene_stylesheet.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/hal/fold_posture.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What a `PreviewSession` is constructed with (scene_session.hpp).
namespace tessera::compiler::codegen::cli {

namespace text = tessera::ui::text;

// The host's synchronous answer to one awaited service call, by `svc::` target and manifest
// method (see PreviewSessionOptions::service_request).
using PreviewServiceRequestFn = std::function<std::expected<eval::Value, std::string>(
    std::string_view target, std::string_view method, const std::vector<eval::Value>& args)>;

struct PreviewSessionOptions {
    float width = 320.0f;
    float height = 240.0f;
    float dpi_scale = 1.0f;
    // The simulated foldable posture (#408); `set_posture()` re-lays out in place.
    tessera::hal::FoldPosture posture = tessera::hal::FoldPosture::None;
    // The simulated skin's safe area (#171); layout inputs, re-laid out on a skin change.
    tessera::hal::WindowInsets insets;
    tessera::hal::CutoutInfo cutouts;
    // The media-independent sheet form (#436); empty keeps the caller's compiled `sheet`.
    std::optional<PreparedPreviewSheets> prepared;
    tessera::ui::style::MediaContext media;
    // State carried from the previous evaluation; `live_component_ids` names every live id.
    const CarriedState* carried = nullptr;
    const std::vector<std::string>* live_component_ids = nullptr;
    // The text measurement seam for every layout this session runs, including the one a
    // post-dispatch rebuild performs. Null keeps the deterministic stub; a real face measures
    // the boxes its glyphs will actually fill (issue #387).
    std::shared_ptr<const text::TextMeasurer> measurer;
    // The designer's override layer (designer-protocol-v1 section 9.2), or null for none. NOT
    // owned: the canvas session owns the layer and it outlives every tree, so each rebuild
    // re-applies the same entries to the tree it just built.
    const OverrideLayer* overrides = nullptr;
    // The default-locale catalog for `message` reads (#1105); null shows the visible id. NOT
    // owned: it is `EvaluatedScene::messages`, kept alive with the module.
    const PreviewMessages* messages = nullptr;
    // The evaluator budget for handlers this session runs (ADR-140 section 5): stored-value
    // bytes, handler steps and expression depth. Defaults to the interpreted-unit contract;
    // a handler that exceeds a cap reports unrun with no partial write. `Budget::unlimited()`
    // opts out explicitly. Installed once here, so every `evaluator_.run` path (scene events,
    // size observations, form callbacks) is bounded alike; the step counter resets per
    // dispatch, as the spike's host does.
    eval::Evaluator::Budget budget;
    // The host's answer to an awaited service call, or null for no channel (an awaited
    // call then fails its run by name). The fire-and-forget `callService` sink is separate
    // and untouched. Synchronous by design: a real host answers on its completion queue.
    PreviewServiceRequestFn service_request;
    // Starts of async effects per session (ADR-104 spike parity): a loop that keeps
    // changing its own dependency stops here instead of running forever.
    std::size_t max_effect_runs = 64;
    // The program around the tree (scene_host.hpp), or null. NOT owned.
    PreviewHost* host = nullptr;
    // The state of the component instances carried across an edit or loaded from a snapshot.
    const std::vector<CarriedInstance>* carried_instances = nullptr;
};

} // namespace tessera::compiler::codegen::cli
