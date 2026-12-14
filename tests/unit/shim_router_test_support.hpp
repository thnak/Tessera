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
    // `expand_at_once` false defers expansion and analysis to `expand()` (the cross-file fixture
    // binds an imported record alias first, as the drivers do). `path` is the file name the
    // lowering reports, so two files of one project stay distinct.
    ShimFile(std::string text, std::string path, bool expand_at_once)
        : file(std::move(path)),
          source(std::move(text)),
          parsed(jsx::parse_module(source)),
          map(source),
          sink(map, jsx::Limits{}) {
        if (expand_at_once) {
            expand();
        }
    }
    void expand() {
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
        return lowering::ModuleSource{file.empty() ? std::string_view("ui/Nav.tsx") : file,
                                      parsed.root.get(), &analyzed, &map};
    }

    std::string file;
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

// A two-file project (#1187 item 1): `types.tsx` declares the record the reader's file imports, so
// cross-file `useOutletContext<T>`. The declaring file's alias is bound with `import_outlet_types`
// before the reader's expansion runs, exactly as the drivers bind it. Both files are expanded
// separately; the reader's expansion happens in `finish`, after the binding, so the ordering the
// drivers guarantee (declaring finished first) is visible to the test.
struct CrossFileOutlet {
    CrossFileOutlet(std::string declaring, std::string reader)
        : decl(std::move(declaring), std::string("ui/types.tsx"), false),
          read(std::move(reader), std::string("ui/screen.tsx"), false) {}
    CrossFileOutlet(const CrossFileOutlet&) = delete;
    CrossFileOutlet& operator=(const CrossFileOutlet&) = delete;

    // Binds `decl`'s exported record aliases into `read`, per the reader's imports from the
    // declaring path, before `expand_custom_hooks` runs on the reader. Returns the first error of
    // the reader's shim/rules passes, empty when clean.
    [[nodiscard]] std::string finish() {
        if (read.parsed.root != nullptr && decl.parsed.root != nullptr) {
            jsx::import_outlet_types(*read.parsed.root, *decl.parsed.root, "./types");
            read.metrics = jsx::expand_custom_hooks(*read.parsed.root, read.map,
                                                    jsx::FrontEndOptions{}, read.sink);
            read.analyzed = rules::analyze_module(*read.parsed.root, read.map, jsx::Limits{},
                                                  nullptr, &read.metrics.call_sites);
        }
        return read.first_code();
    }

    [[nodiscard]] bool lower(std::string_view module_name) {
        (void)finish();
        check(read.first_code().empty(),
              "cross-file reader is clean: " + read.first_code() + " " + read.first_message());
        if (!read.first_code().empty()) {
            return false;
        }
        const std::vector<lowering::ModuleSource> sources{decl.module_source(),
                                                          read.module_source()};
        result = lowering::lower_project(sources, module_name);
        check(result.has_value(), "cross-file lowering succeeds");
        return result.has_value();
    }

    ShimFile decl;
    ShimFile read;
    lowering::ModuleLoweringResult result = std::unexpected(lowering::NodeLoweringErrors{});
};

// The IR of a clean two-file fixture (#1187 item 1), or null after reporting. `screen.tsx` reads
// the outlet context of a record `types.tsx` declares; the alias is bound before the reader's
// expansion runs, as the drivers bind it. Named in `nav` after the module lowered.
struct CrossFileLowered {
    CrossFileLowered(std::string declaring, std::string reader,
                     std::string_view module_name = "nav")
        : cross(std::move(declaring), std::move(reader)) {
        check(cross.decl.parsed.ok(), "declaring file parses: " + codes(cross.decl.parsed));
        check(cross.read.parsed.ok(), "reader file parses: " + codes(cross.read.parsed));
        if (cross.lower(module_name)) {
            nav = find_component(*cross.result, "Nav");
        }
    }
    CrossFileOutlet cross;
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
