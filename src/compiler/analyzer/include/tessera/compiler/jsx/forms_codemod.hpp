// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::jsx {

// The react-hook-form codemod (ADR-107 follow-up, docs/specs/forms-and-validation-v1.md section
// 10.4): rewrites a TSX file that uses `useForm`, `register`, `Controller`, `handleSubmit`,
// `formState`, `reset` and a zod schema into the explicit Tessera form, the same code the forms
// shim lowers to at compile time. The shim's own decisions drive it (every AST change it makes
// records a text edit), so the codemod and the compiler cannot disagree, and everything the shim
// does not touch (comments, formatting, the rest of the component) is kept byte for byte.
struct FormsCodemodResult {
    std::string text;                    // the rewritten source (the input when nothing changed)
    std::vector<Diagnostic> diagnostics; // shim errors and warnings, in report order
    bool changed = false;

    // False after an error: `text` is then the unmodified input and nothing was rewritten.
    [[nodiscard]] bool ok() const {
        for (const Diagnostic& diagnostic : diagnostics) {
            if (diagnostic.severity == Severity::Error) {
                return false;
            }
        }
        return true;
    }
};

[[nodiscard]] FormsCodemodResult codemod_forms(std::string_view source);

} // namespace tessera::compiler::jsx
