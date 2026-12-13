// SPDX-License-Identifier: MIT

// The TSX fixture of the #1199 end-to-end test: a parent maps a list of names and binds a *scene
// event* (`onClick`) on the template's `View` to an inline handler that reads the loop item and
// index. Compiled to `SceneEventHost.g.hpp` at build time, so the test observes what the generated
// C++ really does: one item-scoped adapter object per row, each reaching that row's values.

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

namespace tessera::test::list_scene_event {

namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

// `i` is the loop index, `entry` the item. The `onClick` handler reads both and calls the
// component's own callback prop `onPicked` with `i + 1`.
inline constexpr const char* kHost =
    "import { useState } from \"tessera\";\n"
    "export type HostProps = { onPicked?: (n: int) => void };\n"
    "export function Host({ onPicked }: HostProps) {\n"
    "  const [names, setNames] = useState<string[]>([\"a\", \"b\", \"c\"]);\n"
    "  const [last, setLast] = useState<int>(0);\n"
    "  const [shift, setShift] = useState<int>(0);\n"
    "  const [name, setName] = useState<string>(\"none\");\n"
    "  return (\n"
    "    <View>\n"
    "      {names.slice(shift).map((entry, i) => (\n"
    "        <View key={i} role=\"radio\"\n"
    "              onClick={() => { setLast(i + 1); setName(entry); onPicked(i + 1); }}>\n"
    "          <Text>{entry}</Text>\n"
    "        </View>\n"
    "      ))}\n"
    "      <Button onClick={() => setShift(1)}><Text>swap</Text></Button>\n"
    "      <Text>{last}</Text>\n"
    "      <Text>{name}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// Issue #1239: a scene-event handler in a template over a record list that reads only dotted
// leaves (`n.id`). Field-granular: the adapter stores the leaf, not the whole record.
inline constexpr const char* kRecordHost =
    "import { useState } from \"tessera\";\n"
    "export type Note = { id: int; title: string };\n"
    "export function Host() {\n"
    "  const [notes, setNotes] = useState<Note[]>([]);\n"
    "  const [last, setLast] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      {notes.map((n) => (\n"
    "        <View key={n.id} role=\"radio\" onClick={() => setLast(n.id)}>\n"
    "          <Text>{n.title}</Text>\n"
    "        </View>\n"
    "      ))}\n"
    "      <Text>{last}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// Compiles `source` through the real front end. Nullopt with `error` set on any diagnostic.
inline std::optional<ir::IrModule> compile_source(const char* source, std::string& error) {
    const jsx::ModuleParseResult host = jsx::parse_module(source);
    const jsx::SourceMap host_map(source);
    if (!host.ok()) {
        error = "the fixture does not parse";
        return std::nullopt;
    }
    const rules::AnalyzedModule host_analyzed =
        rules::analyze_module(*host.root, host_map, {}, nullptr, nullptr, nullptr);
    if (host_analyzed.has_errors()) {
        error = std::string("analysis: ") + std::string(host_analyzed.diagnostics.front().code) +
                ": " + host_analyzed.diagnostics.front().message;
        return std::nullopt;
    }
    const std::vector<lowering::ModuleSource> sources{lowering::ModuleSource{
        "ui/SceneEventHost.tsx", host.root.get(), &host_analyzed, &host_map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "list_scene_event");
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
    if (!tessera::compiler::ids::assign_identity(module, "list_scene_event").has_value()) {
        error = "identity assignment failed";
        return std::nullopt;
    }
    return module;
}

inline std::optional<ir::IrModule> compile(std::string& error) {
    return compile_source(kHost, error);
}

} // namespace tessera::test::list_scene_event
