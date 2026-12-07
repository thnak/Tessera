// SPDX-License-Identifier: MIT

// ADR-097 section 3: the one contract every optimization pass has.

#pragma once

#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/ir/optimize/analysis.hpp"
#include "tessera/compiler/ir/optimize/remark.hpp"

#include <cstdint>
#include <span>
#include <string_view>

namespace tessera::compiler::ir::optimize {

enum class PassResult : std::uint8_t { Unchanged, Changed };

// A pass is deterministic and pure: no clock, path or random input, the same IR in gives the same
// IR out, and the result is valid IR. It reaches other facts through the `AnalysisManager`, never
// through another component's headers.
class Pass {
public:
    virtual ~Pass() = default;

    // Kebab-case and unique: the key of `compiler.passes.<name>`, `--remarks=<name>` and
    // `--dump-ir-after=<name>`.
    [[nodiscard]] virtual std::string_view name() const = 0;
    // `TESSERA_OPT_<NAME>`, listed in docs/specs/compiler-diagnostics-v1.md.
    [[nodiscard]] virtual std::string_view code() const = 0;
    // The analyses the pass asks for, by name.
    [[nodiscard]] virtual std::span<const std::string_view> requires_analyses() const {
        return {};
    }
    // What stays valid when `run` reports a change.
    [[nodiscard]] virtual PreservedAnalyses preserves() const = 0;

    virtual PassResult run(IrModule& module, AnalysisManager& analyses, RemarkSink& remarks) = 0;

    // What the pass does when `compiler.optimize` or `compiler.passes.<name>` switches it off:
    // its checks still run, so diagnostics do not depend on the switch, and the module is left in
    // the conservative state the pass would otherwise have established. The default does nothing.
    virtual PassResult run_disabled(IrModule& module, AnalysisManager& analyses,
                                    RemarkSink& remarks) {
        (void)module;
        (void)analyses;
        (void)remarks;
        return PassResult::Unchanged;
    }
};

} // namespace tessera::compiler::ir::optimize
