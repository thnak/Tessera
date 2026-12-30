// SPDX-License-Identifier: MIT

#pragma once

#include "scene_evaluate.hpp"
#include "scene_stylesheet.hpp"

#include <expected>
#include <string_view>

namespace tessera::compiler::codegen::cli {

// The part of `CanvasSceneSession::start()` that compiles: parse, analyse, lower and prepare the
// imported sheets. It reads only its arguments and touches no session, so a host with a window runs
// it on a worker and hands the result to `start()` on the UI thread.
struct CanvasEvaluation {
    std::expected<EvaluatedScene, EvaluateError> scene;
    PreviewSheets sheets; // empty when `scene` failed
};

[[nodiscard]] CanvasEvaluation
evaluate_for_canvas(const ProjectInput& project, std::string_view salt, std::string_view component);

} // namespace tessera::compiler::codegen::cli
