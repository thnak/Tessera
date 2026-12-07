// SPDX-License-Identifier: MIT

// ADR-097 section 1: the optimize stage, a fixed ordered list of passes.

#pragma once

#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/ir/optimize/analysis.hpp"
#include "tessera/compiler/ir/optimize/pass.hpp"
#include "tessera/compiler/ir/optimize/remark.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::ir::optimize {

// `compiler` of tessera.json (docs/specs/project-config-v1.md) plus the test hooks.
struct PipelineConfig {
    bool optimize = true; // `compiler.optimize`: false switches every pass off
    // `compiler.passes.<name>`, true for `on`, in document order.
    std::vector<std::pair<std::string, bool>> passes;
    // Run `ir::validate` after every pass and report what it finds (tests and CI); a normal build
    // validates once at the end, which is the caller's job.
    bool validate_after_each_pass = false;
    // `--dump-ir-after=<pass>`: keep the canonical IR JSON after this pass; empty keeps none.
    std::string dump_ir_after;

    [[nodiscard]] bool enabled(std::string_view pass) const;
};

struct IrDump {
    std::string pass;
    std::string json;
};

struct ValidationFailure {
    std::string pass; // the pass after which the module stopped validating
    std::vector<IrDiagnostic> diagnostics;
};

struct PipelineReport {
    std::vector<Remark> remarks;
    std::vector<IrDump> dumps;
    std::vector<ValidationFailure> validation_failures;
};

class PassPipeline {
public:
    explicit PassPipeline(std::vector<std::unique_ptr<Pass>> passes)
        : passes_(std::move(passes)) {}

    // The compiler's own list, in the order of src/compiler/ir/src/optimize_standard_pipeline.cpp.
    [[nodiscard]] static PassPipeline standard();

    [[nodiscard]] const std::vector<std::unique_ptr<Pass>>& passes() const noexcept {
        return passes_;
    }

    // Runs each pass in order over `module`. A pass that is off runs `run_disabled`. A pass that
    // reports a change drops the analyses it does not preserve.
    [[nodiscard]] PipelineReport run(IrModule& module, const ProjectInputs& inputs,
                                     const PipelineConfig& config) const;

private:
    std::vector<std::unique_ptr<Pass>> passes_;
};

// The names of the standard passes, in pipeline order: what `compiler.passes` and the CLI flags
// accept.
[[nodiscard]] std::vector<std::string_view> standard_pass_names();

} // namespace tessera::compiler::ir::optimize
