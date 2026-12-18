// SPDX-License-Identifier: MIT

// Shared helper of the SVG gradient/text rewrite tests (issue #1159): runs the front-end shim
// pass (`expand_shims`, which includes the `<svg>` rewrite) on a wrapped component and dumps the
// rewritten module plus the diagnostic codes.
#pragma once

#include "jsx_test_util.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <string>
#include <string_view>

namespace jsx_svg_rewrite {

inline std::string wrap(std::string_view body) {
    return "export function Icon() {\n  return " + std::string(body) + ";\n}\n";
}

struct Rewritten {
    std::string dumped;
    std::string codes;
    std::string suggestion;
    std::string message;
    bool error = false;
};

inline Rewritten rewrite(std::string_view body) {
    using namespace tessera::compiler::jsx;
    const std::string source = wrap(body);
    auto parsed = parse_module(source);
    Rewritten out;
    if (parsed.root == nullptr) {
        out.dumped = "<null>";
        return out;
    }
    const SourceMap map(source);
    DiagnosticSink sink(map, Limits{});
    expand_shims(*parsed.root, sink);
    out.dumped = dump(*parsed.root);
    for (const Diagnostic& diagnostic : sink.diagnostics()) {
        out.codes += std::string(diagnostic.code) + ";";
        out.suggestion = diagnostic.suggestion;
        out.message = diagnostic.message;
        out.error = out.error || diagnostic.severity == Severity::Error;
    }
    return out;
}

} // namespace jsx_svg_rewrite
