// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/limits.hpp"

#include <string_view>
#include <vector>

// The script dialect of the front end: a plain TypeScript module of values and functions, as a
// design-time mock file is written (docs/specs/studio-mock-services-v1.md section 3.4). It is the
// same lexer, expression parser and statement parser as a component file, with mutation allowed
// (assignment, `++`, `let`, `while`, `for`, `throw`, `try`) and every type annotation skipped.
// Nothing in the compiler reads it: it is run by the dev tool's mock runner.
namespace tessera::compiler::jsx {

struct ScriptModule {
    std::vector<ExprPtr> statements; // `const`, `let`, `function` and expressions, in order
    ExprPtr exported;                // the `export default` expression, or null
};

struct ScriptParseResult {
    ScriptModule module;
    std::vector<Diagnostic> diagnostics; // any error means the module must not run

    [[nodiscard]] bool ok() const {
        for (const Diagnostic& diagnostic : diagnostics) {
            if (diagnostic.severity == Severity::Error) {
                return false;
            }
        }
        return true;
    }
};

// Codes are `TESSERA_MOCK_*` for what a mock may not do (`import`, `async`, a construct the runner
// does not have) and the front end's own codes for syntax errors.
[[nodiscard]] ScriptParseResult parse_script(std::string_view source, const Limits& limits = {});

} // namespace tessera::compiler::jsx
