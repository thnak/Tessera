// SPDX-License-Identifier: MIT

#include "optimize_stage.hpp"

#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

jsx::Diagnostic promoted_warning(const ir::optimize::Remark& remark) {
    const ir::SourceSpan& at = remark.span;
    std::string message = remark.message;
    if (!remark.reason.empty()) {
        message += ": " + remark.reason;
    }
    return jsx::Diagnostic{remark.code,
                           jsx::Severity::Warning,
                           std::move(message),
                           jsx::ResolvedSpan{jsx::Span{at.offset, at.length},
                                             jsx::Location{at.line, at.column},
                                             jsx::Location{at.end_line, at.end_column}},
                           remark.suggestion,
                           std::nullopt,
                           at.file};
}

} // namespace

void run_optimize_stage(LoweredModule& module, std::span<const StylesheetFile> sheets,
                        const ir::optimize::PipelineConfig& config,
                        ir::optimize::PipelineReport* report) {
    // The passes take the IR module the rest of the compiler uses: move the lowered parts in and
    // back, so a pass sees exactly what lowering produced and nothing is copied.
    ir::IrModule ir_module;
    ir_module.name = std::move(module.name);
    ir_module.components = std::move(module.components);
    ir_module.bindings = std::move(module.bindings);
    ir_module.stylesheets = std::move(module.stylesheets);
    ir_module.types = std::move(module.types);
    ir_module.stores = std::move(module.stores);
    ir_module.dynamic_features = std::move(module.dynamic_features);

    std::vector<ir::optimize::StylesheetText> texts;
    texts.reserve(sheets.size());
    for (const StylesheetFile& sheet : sheets) {
        texts.push_back(ir::optimize::StylesheetText{sheet.path, sheet.text});
    }
    ir::optimize::PipelineReport result = ir::optimize::PassPipeline::standard().run(
        ir_module, ir::optimize::ProjectInputs{texts}, config);

    module.name = std::move(ir_module.name);
    module.components = std::move(ir_module.components);
    module.bindings = std::move(ir_module.bindings);
    module.stylesheets = std::move(ir_module.stylesheets);
    module.types = std::move(ir_module.types);
    module.stores = std::move(ir_module.stores);
    module.dynamic_features = std::move(ir_module.dynamic_features);

    for (const ir::optimize::Remark& remark : result.remarks) {
        if (remark.warning) {
            module.warnings.push_back(LoweringWarning{remark.span.file, promoted_warning(remark)});
        }
    }
    if (report != nullptr) {
        *report = std::move(result);
    }
}

} // namespace tessera::compiler::lowering::internal
