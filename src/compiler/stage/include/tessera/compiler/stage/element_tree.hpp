// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/node.hpp"
#include "tessera/stage/builder.hpp"

#include <expected>
#include <string>

// The evaluator hookup of Stage (ADR-126 slice 1): an IR `Stage` node becomes the
// stage::ElementNode tree the builder validates and turns into StageScene commands. The preview and
// the generative UI sandbox run this path; generated C++ builds the same tree from its own members.
// Both then call stage::build_stage, so the differential test of the IR spec reduces to comparing
// scene dumps.

namespace tessera::compiler::stage_ir {

struct TreeError {
    std::string code; // "stage.eval", "stage.prop_type", "stage.frame_expr", "stage.node"
    std::string message;
    std::string path; // "Stage/Mesh[0]" style path of the offending element
};

// `stage` must be a NodeKind::Stage node. Props the Stage catalog does not list on the root (the
// usual box props: className, id, aria-*) belong to the 2D box and are skipped; an unknown prop of a
// Stage3D is kept so the builder reports it with its path. `scope` supplies the state and props the
// expressions read.
[[nodiscard]] std::expected<stage::ElementNode, TreeError>
element_tree_from_ir(const ir::Node& stage, eval::Evaluator& evaluator, const eval::Scope& scope);

} // namespace tessera::compiler::stage_ir
