// SPDX-License-Identifier: MIT
//
// What a list inside a list does not support is refused by name, from TSX
// (docs/design/compiler-node-state.md section 6). What it does support is compiled and run by
// codegen_nested_list_runtime.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

int failures = 0;

// The first error of compiling a component whose returned tree is `body`, or "" when it compiles.
std::string first_error(std::string_view body) {
    const std::string text = std::string(R"(import { useState } from 'react';
type Group = { id: string; names: string[] };
export default function App() {
  const [groups, setGroups] = useState<Group[]>([]);
  return (
)") + std::string(body) + "\n  );\n}\n";
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    if (!parsed.ok()) {
        return "parse error";
    }
    const jsx::SourceMap map(text);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    if (analyzed.has_errors()) {
        return analyzed.diagnostics.front().message;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/App.tsx", parsed.root.get(), &analyzed, &map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "demo");
    if (!lowered) {
        return lowered.error().front().message;
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    return generated ? std::string() : generated.error().front();
}

void expect_error(std::string_view body, std::string_view needle, std::string_view what) {
    const std::string error = first_error(body);
    if (error.find(needle) == std::string::npos) {
        tessera::testing::err() << "FAIL: " << what << ": got \"" << error << "\"\n";
        ++failures;
    }
}

} // namespace

int main() {
    const std::string two = first_error(R"(<div>{groups.map((g) => <div key={g.id}>
      {g.names.filter((n) => n !== g.id).map((n, i) => <p key={n}>{g.id}{n}{i}</p>)}
    </div>)}</div>)");
    if (!two.empty()) {
        tessera::testing::err() << "FAIL: two levels compile: " << two << "\n";
        ++failures;
    }
    expect_error(R"(<div>{groups.map((g) => <div key={g.id}>{g.names.map((n) => <div key={n}>
      {g.names.map((m) => <p key={m}>{m}</p>)}</div>)}</div>)}</div>)",
                 "deeper than 2", "a third level is refused");
    expect_error(R"(<div>{groups.map((g) => <div key={g.id}>
      {g.names.map((g) => <p key={g}>{g}</p>)}</div>)}</div>)",
                 "reuses a callback parameter name", "a shadowed outer name is refused");
    expect_error(R"(<div>{groups.map((g) => <div key={g.id}>
      {g.names.map((n) => <p key={g.id}>{n}</p>)}</div>)}</div>)",
                 "must read the loop item or index", "an inner key reads its own loop");
    expect_error(R"(<div>{groups.map((g) => <div key={g.id}><AnimatePresence>
      {g.names.map((n) => <p key={n}>{n}</p>)}</AnimatePresence></div>)}</div>)",
                 "not supported at the second level", "presence on an inner list is refused");
    expect_error(R"(<div>{groups.map((g) => <div key={g.id}><VirtualList itemSize={20}>
      {g.names.map((n) => <p key={n}>{n}</p>)}</VirtualList></div>)}</div>)",
                 "a virtual collection", "a virtual collection inside a list is refused");
    expect_error(R"(<div>{groups.map((g) => <div key={g.id}>
      {g.names.map((n) => <input key={n} value={n} />)}</div>)}</div>)",
                 "per-item edit controller", "a text field in an inner row is refused");
    return failures == 0 ? 0 : 1;
}
