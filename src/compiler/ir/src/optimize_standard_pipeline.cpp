// SPDX-License-Identifier: MIT

// The compiler's pass list (ADR-097 section 1). The order is code and is reviewed like code: a
// pass that needs another's result comes after it.

#include "optimize_dead_hooks.hpp"
#include "optimize_windowing.hpp"
#include "tessera/compiler/ir/optimize/pipeline.hpp"

#include <utility>

namespace tessera::compiler::ir::optimize {

PassPipeline PassPipeline::standard() {
    std::vector<std::unique_ptr<Pass>> passes;
    passes.push_back(internal::make_windowing_pass());
    passes.push_back(internal::make_dead_hooks_pass());
    return PassPipeline(std::move(passes));
}

std::vector<std::string_view> standard_pass_names() {
    const PassPipeline pipeline = PassPipeline::standard();
    std::vector<std::string_view> names;
    for (const std::unique_ptr<Pass>& pass : pipeline.passes()) {
        names.push_back(pass->name()); // string literals: they outlive the pipeline
    }
    return names;
}

} // namespace tessera::compiler::ir::optimize
