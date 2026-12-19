// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_router_shim` runtime test (issue #1118): it compiles a TSX file
// that routes with the react-router-dom shim (Routes, nested and index Route, Outlet, NavLink,
// useLocation, useParams) through the real front end (parse, shim pass, analyse, lower, generate)
// and writes the generated bases (`Shell.g.hpp`, `Frame.g.hpp`) into the directory given as
// argv[1]. The runtime test mounts them over a real `NavRouterService`. Exit 1 with the first
// diagnostic on any front-end failure.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

constexpr const char* kSource =
    "import { Routes, Route, Outlet, NavLink, useLocation, useParams, useOutletContext, "
    "useBlocker, useSearchParams, Navigate } from \"react-router-dom\";\n"
    "import { Children, useState } from \"tessera\";\n"
    "export type Crumb = { title: string };\n"
    "export type FrameProps = { children: Children; title: string };\n"
    "export function Frame({ children, title }: FrameProps) {\n"
    "  const crumb: Crumb = { title: title };\n"
    "  return <View><Text>frame</Text><Outlet context={crumb} /></View>;\n"
    "}\n"
    "export type PlainProps = { children: Children };\n"
    "export function Plain({ children }: PlainProps) {\n"
    "  return <View><Text>plain</Text><Outlet /></View>;\n"
    "}\n"
    "export function Detail() {\n"
    "  const crumb = useOutletContext<Crumb>();\n"
    "  return <Text>{`ctx=${crumb.title}`}</Text>;\n"
    "}\n"
    "export function DetailLabel() {\n"
    "  const crumb = useOutletContext<Crumb>();\n"
    "  return <Text>{`deep=${crumb.title}`}</Text>;\n"
    "}\n"
    "export function Wrapper() {\n"
    "  return <View><Text>wrap</Text><DetailLabel /></View>;\n"
    "}\n"
    "export function DeepWrapper() {\n"
    "  return <View><Text>deep-wrap</Text><Wrapper /></View>;\n"
    "}\n"
    "export function Shell() {\n"
    "  const { pathname } = useLocation();\n"
    "  const { id } = useParams();\n"
    "  return <View>\n"
    "    <Text>{pathname}</Text>\n"
    "    <Text>{`id=${id}`}</Text>\n"
    "    <NavLink to=\"/orders\" className=\"nav\">Orders</NavLink>\n"
    "    <Routes>\n"
    "      <Route path=\"/\" element={<Text>home</Text>} />\n"
    "      <Route path=\"/plain\" element={<Plain />}>\n"
    "        <Route index element={<Text>p-index</Text>} />\n"
    "      </Route>\n"
    "      <Route path=\"/orders\" element={<Frame title={pathname} />}>\n"
    "        <Route index element={<Text>list</Text>} />\n"
    "        <Route path=\":id\" element={<Detail />} />\n"
    "        <Route path=\"deep\" element={<Wrapper />} />\n"
    "        <Route path=\"deeper\" element={<DeepWrapper />} />\n"
    "      </Route>\n"
    "    </Routes>\n"
    "  </View>;\n"
    "}\n"
    "export function Guard() {\n"
    "  const [dirty, setDirty] = useState<bool>(true);\n"
    "  const blocker = useBlocker(dirty);\n"
    "  const [params, setParams] = useSearchParams();\n"
    "  const page = params.get(\"page\");\n"
    "  return <View onClick={() => setParams({ page: \"9\" })}>\n"
    "    <Text>{blocker.state === \"blocked\" ? \"ask\" : \"edit\"}</Text>\n"
    "    <Text>{`page=${page}`}</Text>\n"
    "    <View onPointerDown={() => blocker.proceed()} />\n"
    "    <View onPointerUp={() => blocker.reset()} />\n"
    "    <View onFocus={() => setDirty(false)} />\n"
    "  </View>;\n"
    "}\n"
    "export function Dual() {\n"
    "  const [a, setA] = useState<bool>(true);\n"
    "  const [b, setB] = useState<bool>(true);\n"
    "  const first = useBlocker(a);\n"
    "  const second = useBlocker(() => b);\n"
    "  return <View>\n"
    "    <Text>{first.state}</Text>\n"
    "    <View onClick={() => setA(false)} />\n"
    "    <View onClick={() => setB(false)} />\n"
    "  </View>;\n"
    "}\n"
    "export function Filters() {\n"
    "  const [params, setParams] = useSearchParams<{ page: int; q: string; open: bool }>();\n"
    "  return <View>\n"
    "    <Text>{`page=${params.get(\"page\")}`}</Text>\n"
    "    <Text>{`q=${params.get(\"q\")}`}</Text>\n"
    "    <Text>{params.get(\"open\") ? \"open\" : \"closed\"}</Text>\n"
    "    <Text>{params.has(\"q\") ? \"has\" : \"none\"}</Text>\n"
    "    <View onClick={() => setParams({ page: 5, q: \"x y\", open: true })} />\n"
    "  </View>;\n"
    "}\n"
    "export function Paged() {\n"
    "  const [params] = useSearchParams({ page: 1, sort: \"name\" });\n"
    "  return <View>\n"
    "    <Text>{`page=${params.get(\"page\")}`}</Text>\n"
    "    <Text>{params.get(\"sort\")}</Text>\n"
    "  </View>;\n"
    "}\n"
    "export function Redirect() {\n"
    "  return <View><Navigate to=\"/plain\" replace /></View>;\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_router_shim_emit <out-dir>\n";
        return 2;
    }

    const std::string text = kSource;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    if (!parsed.ok()) {
        tessera::testing::err() << "the fixture does not parse\n";
        return 1;
    }
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
        if (diagnostic.severity == jsx::Severity::Error) {
            tessera::testing::err()
                << "shim: " << diagnostic.code << ": " << diagnostic.message << "\n";
            return 1;
        }
    }
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    if (analyzed.has_errors()) {
        tessera::testing::err() << "analysis: " << analyzed.diagnostics.front().code << ": "
                                << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Shell.tsx", parsed.root.get(), &analyzed, &map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "demo");
    if (!lowered) {
        tessera::testing::err() << "lowering: " << lowered.error().front().code << ": "
                                << lowered.error().front().message << "\n";
        return 1;
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    if (!generated) {
        tessera::testing::err() << "codegen: " << generated.error().front() << "\n";
        return 1;
    }
    for (const codegen::GeneratedFile& file : *generated) {
        tessera::detail::write_if_changed(std::filesystem::path(argv[1]) / file.path, file.text);
    }
    return 0;
}
