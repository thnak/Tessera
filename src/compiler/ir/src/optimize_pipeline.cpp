// SPDX-License-Identifier: MIT

#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/ir/optimize/pipeline.hpp"

#include <algorithm>
#include <utility>

namespace tessera::compiler::ir::optimize {

bool PipelineConfig::enabled(std::string_view pass) const {
    if (!optimize) {
        return false;
    }
    // The last entry for a name wins, so a config that repeats a key behaves like the JSON reader.
    bool on = true;
    for (const auto& [name, value] : passes) {
        if (name == pass) {
            on = value;
        }
    }
    return on;
}

PipelineReport PassPipeline::run(IrModule& module, const ProjectInputs& inputs,
                                 const PipelineConfig& config) const {
    PipelineReport report;
    AnalysisManager analyses(module, inputs);
    RemarkSink sink;
    for (const std::unique_ptr<Pass>& pass : passes_) {
        const PassResult result = config.enabled(pass->name())
                                      ? pass->run(module, analyses, sink)
                                      : pass->run_disabled(module, analyses, sink);
        if (result == PassResult::Changed) {
            analyses.invalidate(pass->preserves());
        }
        if (config.validate_after_each_pass) {
            std::vector<IrDiagnostic> found = validate(module);
            if (!found.empty()) {
                report.validation_failures.push_back(
                    ValidationFailure{std::string(pass->name()), std::move(found)});
            }
        }
        if (!config.dump_ir_after.empty() && config.dump_ir_after == pass->name()) {
            report.dumps.push_back(IrDump{std::string(pass->name()), write_ir_json(module)});
        }
    }
    report.remarks = sink.take();
    return report;
}

} // namespace tessera::compiler::ir::optimize
