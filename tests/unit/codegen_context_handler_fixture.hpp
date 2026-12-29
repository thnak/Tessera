// SPDX-License-Identifier: MIT

// End-to-end fixture of issue #1612: a static context carrying a declared handler directly, and
// a record-valued context carrying one alongside data. The generated C++ is compiled into the test
// so the provider thunk really calls through the provider's generated base.

#pragma once

#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::test::context_handler {

namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

inline constexpr const char* kSource =
    "import { Children } from \"tessera\";\n"
    "import { createContext, useContext, useState } from \"react\";\n"
    "const NavContext = createContext<(href: string) => void>(null);\n"
    "type Nav = { label: string; navigate: (href: string) => void };\n"
    "const NavRecordContext = createContext<Nav>({ label: \"go\" });\n"
    "function NavLink({ href }: { href: string }) {\n"
    "  const navigate = useContext(NavContext);\n"
    "  return <Button onClick={() => navigate(href)}><Text>go</Text></Button>;\n"
    "}\n"
    "export function NavHost({ href }: { href: string }) {\n"
    "  const [last, setLast] = useState<string>(\"\");\n"
    "  const go = (path: string) => setLast(path);\n"
    "  return (\n"
    "    <View>\n"
    "      <NavContext.Provider value={go}>\n"
    "        <NavLink href={href} />\n"
    "      </NavContext.Provider>\n"
    "      <Text>{last}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n"
    "function RecordLink({ href }: { href: string }) {\n"
    "  const nav = useContext(NavRecordContext);\n"
    "  return (\n"
    "    <Button onClick={() => nav.navigate(href)}>\n"
    "      <Text>{nav.label}</Text>\n"
    "    </Button>\n"
    "  );\n"
    "}\n"
    "export function RecordHost({ href }: { href: string }) {\n"
    "  const [last, setLast] = useState<string>(\"\");\n"
    "  const go = (path: string) => setLast(path);\n"
    "  return (\n"
    "    <View>\n"
    "      <NavRecordContext.Provider value={{ label: \"route\", navigate: go }}>\n"
    "        <RecordLink href={href} />\n"
    "      </NavRecordContext.Provider>\n"
    "      <Text>{last}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n"
    "type NavLayoutProps = { children: Children };\n"
    "export function NavLayout({ children }: NavLayoutProps) {\n"
    "  const [last, setLast] = useState<string>(\"\");\n"
    "  const go = (path: string) => setLast(path);\n"
    "  return (\n"
    "    <View>\n"
    "      <NavContext.Provider value={go}>{children}</NavContext.Provider>\n"
    "      <Text>{last}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n"
    "export function SlotHost({ href }: { href: string }) {\n"
    "  return (\n"
    "    <NavLayout>\n"
    "      <NavLink href={href} />\n"
    "    </NavLayout>\n"
    "  );\n"
    "}\n"
    "export function MappedLinks() {\n"
    "  const [rows, setRows] = useState<string[]>([\"/mapped\"]);\n"
    "  return (\n"
    "    <NavLayout>\n"
    "      {rows.map((row) => <NavLink key={row} href={row} />)}\n"
    "    </NavLayout>\n"
    "  );\n"
    "}\n"
    "const ToneContext = createContext<string>(\"none\");\n"
    "function Mark({ name }: { name: string }) {\n"
    "  const tone = useContext(ToneContext);\n"
    "  return <Text>{`${name}:${tone}`}</Text>;\n"
    "}\n"
    "type BoxProps = { tone: string; children: Children };\n"
    "export function Box({ tone, children }: BoxProps) {\n"
    "  return (\n"
    "    <View>\n"
    "      <ToneContext.Provider value={tone}>{children}</ToneContext.Provider>\n"
    "    </View>\n"
    "  );\n"
    "}\n"
    "export function BoxPage({ tone }: { tone: string }) {\n"
    "  return (\n"
    "    <Box tone={tone}>\n"
    "      <Mark name=\"slot\" />\n"
    "    </Box>\n"
    "  );\n"
    "}\n"
    "export function MappedPage({ tone }: { tone: string }) {\n"
    "  const [rows, setRows] = useState<string[]>([\"a\", \"b\"]);\n"
    "  return (\n"
    "    <Box tone={tone}>\n"
    "      {rows.map((row) => <Mark key={row} name={row} />)}\n"
    "    </Box>\n"
    "  );\n"
    "}\n"
    "export function MappedDirect({ tone }: { tone: string }) {\n"
    "  const [rows, setRows] = useState<string[]>([\"d\"]);\n"
    "  return (\n"
    "    <View>\n"
    "      <ToneContext.Provider value={tone}>\n"
    "        {rows.map((row) => <Mark key={row} name={row} />)}\n"
    "      </ToneContext.Provider>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

inline std::optional<ir::IrModule> compile(std::string& error) {
    const jsx::ModuleParseResult parsed = jsx::parse_module(kSource);
    const jsx::SourceMap source_map(kSource);
    if (!parsed.ok()) {
        error = "the fixture does not parse";
        return std::nullopt;
    }
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, source_map, {}, nullptr, nullptr, nullptr);
    if (analyzed.has_errors()) {
        error = std::string("analysis: ") + std::string(analyzed.diagnostics.front().code) + ": " +
                analyzed.diagnostics.front().message;
        return std::nullopt;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Nav.tsx", parsed.root.get(), &analyzed, &source_map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "context_handler");
    if (!lowered) {
        error = "lowering: " + std::string(lowered.error().front().code) + ": " +
                lowered.error().front().message;
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    if (!tessera::compiler::ids::assign_identity(module, "context_handler").has_value()) {
        error = "identity assignment failed";
        return std::nullopt;
    }
    return module;
}

} // namespace tessera::test::context_handler
