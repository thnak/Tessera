// SPDX-License-Identifier: MIT

#include "scene_canvas_evaluation.hpp"

namespace tessera::compiler::codegen::cli {

CanvasEvaluation evaluate_for_canvas(const ProjectInput& project, std::string_view salt,
                                     std::string_view component) {
    CanvasEvaluation out{evaluate_project(project, salt, component), {}};
    if (out.scene) {
        out.sheets = prepare_preview_sheets(out.scene->sheets);
    }
    return out;
}

} // namespace tessera::compiler::codegen::cli
