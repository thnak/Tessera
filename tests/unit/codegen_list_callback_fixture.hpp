// SPDX-License-Identifier: MIT

// The TSX fixture of the #1196 end-to-end test: a callee with a payload-free callback prop and a
// slot, and a parent that renders one instance per list item whose `onPick` handler reads the loop
// item and index. Compiled to `Host.g.hpp` at build time, so the test observes what the generated
// C++ really does.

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

namespace tessera::test::list_callback {

namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

inline constexpr const char* kPicker =
    "import { Children } from \"tessera\";\n"
    "export type PickerProps = { label: string; onPick: () => void; children: Children };\n"
    "export function Picker({ label, onPick, children }: PickerProps) {\n"
    "  return (\n"
    "    <View role=\"radio\" aria-label={label} onClick={() => onPick()}>{children}</View>\n"
    "  );\n"
    "}\n";

// `i` and `name` are the loop index and item; `onPick` reads both, plus the callback prop
// `onPicked`.
inline constexpr const char* kHost =
    "import { useState } from \"tessera\";\n"
    "import { Picker } from \"./Picker\";\n"
    "export type HostProps = { onPicked?: (n: int) => void };\n"
    "export function Host({ onPicked }: HostProps) {\n"
    "  const [names, setNames] = useState<string[]>([\"a\", \"b\", \"c\"]);\n"
    "  const [last, setLast] = useState<int>(0);\n"
    "  const [shift, setShift] = useState<int>(0);\n"
    "  const [name, setName] = useState<string>(\"none\");\n"
    "  return (\n"
    "    <View>\n"
    "      {names.slice(shift).map((entry, i) => (\n"
    "        <Picker key={i} label={entry}\n"
    "                onPick={() => { setLast(i + 1); setName(entry); onPicked(i + 1); }}>\n"
    "          <Text>{entry}</Text>\n"
    "        </Picker>\n"
    "      ))}\n"
    "      <Button onClick={() => setShift(1)}><Text>swap</Text></Button>\n"
    "      <Text>{last}</Text>\n"
    "      <Text>{name}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// Compiles a callee and a parent source through the real front end. Nullopt with `error` set on
// any diagnostic.
inline std::optional<ir::IrModule> compile_sources(const char* picker_source,
                                                   const char* host_source, std::string& error) {
    const jsx::ModuleParseResult picker = jsx::parse_module(picker_source);
    const jsx::ModuleParseResult host = jsx::parse_module(host_source);
    const jsx::SourceMap picker_map(picker_source);
    const jsx::SourceMap host_map(host_source);
    if (!picker.ok() || !host.ok()) {
        error = "the fixture does not parse";
        return std::nullopt;
    }
    const rules::AnalyzedModule picker_analyzed =
        rules::analyze_module(*picker.root, picker_map, {}, nullptr, nullptr, nullptr);
    const rules::AnalyzedModule host_analyzed =
        rules::analyze_module(*host.root, host_map, {}, nullptr, nullptr, nullptr);
    for (const rules::AnalyzedModule* analyzed : {&picker_analyzed, &host_analyzed}) {
        if (analyzed->has_errors()) {
            error = std::string("analysis: ") + std::string(analyzed->diagnostics.front().code) +
                    ": " + analyzed->diagnostics.front().message;
            return std::nullopt;
        }
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Picker.tsx", picker.root.get(), &picker_analyzed, &picker_map},
        lowering::ModuleSource{"ui/Host.tsx", host.root.get(), &host_analyzed, &host_map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "list_callback");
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
    if (!tessera::compiler::ids::assign_identity(module, "list_callback").has_value()) {
        error = "identity assignment failed";
        return std::nullopt;
    }
    return module;
}

inline std::optional<ir::IrModule> compile(std::string& error) {
    return compile_sources(kPicker, kHost, error);
}

} // namespace tessera::test::list_callback
