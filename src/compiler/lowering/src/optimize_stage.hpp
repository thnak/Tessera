// SPDX-License-Identifier: MIT

// ADR-097: lowering's seam to the optimize stage. The stage lives in the IR layer (the lowering
// core may link nothing else of the project), so this unit only translates between the lowered
// module and the stage: the passes see an `ir::IrModule` and the project's stylesheets, and the
// remarks they promote to warnings come back as `LoweringWarning`s.

#pragma once

#include "tessera/compiler/ir/optimize/pipeline.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"

#include <span>

namespace tessera::compiler::lowering::internal {

// Runs the standard pipeline over `module`'s components. `report` receives every remark, dump and
// validation failure when it is not null. A remark with `warning` set is appended to
// `module.warnings`, in the order the passes reported it.
void run_optimize_stage(LoweredModule& module, std::span<const StylesheetFile> sheets,
                        const ir::optimize::PipelineConfig& config,
                        ir::optimize::PipelineReport* report);

} // namespace tessera::compiler::lowering::internal
