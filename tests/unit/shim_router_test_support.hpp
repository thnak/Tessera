// SPDX-License-Identifier: MIT
//
// Shared fixture of the shim front-end tests (shim_router_tests.cpp, shim_router_nested_tests.cpp):
// parse, run the shim pass through the hook-expansion entry the driver calls, analyse, lower.

#pragma once

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace shim_test {

using namespace lowering_module_test;

// Parse, run the shim pass (through the hook-expansion entry the driver calls), analyse.
struct ShimFile {
    explicit ShimFile(std::string text)
        : source(std::move(text)),
          parsed(jsx::parse_module(source)),
          map(source),
          sink(map, jsx::Limits{}) {
        if (parsed.root != nullptr) {
            metrics = jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
            analyzed = rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr,
                                             &metrics.call_sites);
        }
    }
    ShimFile(const ShimFile&) = delete;
    ShimFile& operator=(const ShimFile&) = delete;

    // The first error of the shim pass, else of the rules, else empty.
    [[nodiscard]] std::string first_code() const {
        for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
            if (diagnostic.severity == jsx::Severity::Error) {
                return std::string(diagnostic.code);
            }
        }
        for (const jsx::Diagnostic& diagnostic : analyzed.diagnostics) {
            if (diagnostic.severity == jsx::Severity::Error) {
                return std::string(diagnostic.code);
            }
        }
        return {};
    }
    // The message of the first shim diagnostic, for a failure line that says why.
    [[nodiscard]] std::string first_message() const {
        for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
            return diagnostic.message + " | " + diagnostic.suggestion;
        }
        return {};
    }
    [[nodiscard]] std::string first_suggestion() const {
        for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
            return diagnostic.suggestion;
        }
        return {};
    }
    [[nodiscard]] lowering::ModuleSource module_source() const {
        return lowering::ModuleSource{"ui/Nav.tsx", parsed.root.get(), &analyzed, &map};
    }

    std::string source;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    jsx::DiagnosticSink sink;
    jsx::ExpansionMetrics metrics;
    rules::AnalyzedModule analyzed;
};

inline std::string app(std::string_view imports, std::string_view body, std::string_view root) {
    return std::string(imports) + "\nexport function Nav({ id }: { id: string }) {\n" +
           std::string(body) + "  return " + std::string(root) + ";\n}\n";
}

// The IR component of a clean file, or null after reporting.
struct Lowered {
    explicit Lowered(std::string text)
        : file(std::move(text)) {
        check(file.parsed.ok(), "parses: " + codes(file.parsed));
        check(file.first_code().empty(),
              "no error: " + file.first_code() + " " + file.first_message());
        const std::vector<lowering::ModuleSource> sources{file.module_source()};
        result = lowering::lower_project(sources, "nav");
        check(result.has_value(), first_message(result));
        if (result) {
            nav = find_component(*result, "Nav");
        }
    }
    ShimFile file;
    lowering::ModuleLoweringResult result = std::unexpected(lowering::NodeLoweringErrors{});
    const ir::Component* nav = nullptr;
};

inline void expect_code(std::string_view what, const std::string& text, std::string_view code) {
    const ShimFile file(text);
    check(file.first_code() == code,
          std::string(what) + ": expected " + std::string(code) + ", got " + file.first_code());
}

inline std::string_view first_observable(const Lowered& lowered) {
    return lowered.nav == nullptr || lowered.nav->observables.empty()
               ? std::string_view()
               : std::string_view(lowered.nav->observables[0].member);
}

} // namespace shim_test
