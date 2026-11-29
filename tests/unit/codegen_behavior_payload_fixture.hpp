// SPDX-License-Identifier: MIT

// The TSX fixture of the #1178 end-to-end test: a component whose `useHotkeys` `onTrigger` arrow
// takes the manifest's `chord` payload and writes it to state. Compiled through the real front end
// into `Chords.g.hpp` at build time, so the test observes what the generated C++ really does with
// the behavior's payload.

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

namespace tessera::test::behavior_payload {

namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

inline constexpr const char* kChords =
    "import { useState } from \"tessera\";\n"
    "export function Chords() {\n"
    "  const [last, setLast] = useState<string>(\"none\");\n"
    "  const [hits, setHits] = useState<int>(0);\n"
    "  const [kind, setKind] = useState<string>(\"-\");\n"
    "  const keys = useHotkeys({ chords: \"ctrl+s,escape\",\n"
    "                            onTrigger: (chord) => { setLast(chord); setHits(hits + 1); } });\n"
    "  const record = useHotkeys({ chords: \"ctrl+k\",\n"
    "                              onTrigger: (chord, e) => e.key === \"k\" && setKind(\"key-k\") "
    "});\n"
    "  return (\n"
    "    <View>\n"
    "      <Text>{last}</Text>\n"
    "      <Text>{hits}</Text>\n"
    "      <Text>{kind}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// Compiles the source through the real front end. Nullopt with `error` set on any diagnostic.
inline std::optional<ir::IrModule> compile(std::string& error) {
    const jsx::ModuleParseResult parsed = jsx::parse_module(kChords);
    const jsx::SourceMap map(kChords);
    if (!parsed.ok()) {
        error = "the fixture does not parse";
        return std::nullopt;
    }
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, {}, nullptr, nullptr, nullptr);
    if (analyzed.has_errors()) {
        error = std::string("analysis: ") + std::string(analyzed.diagnostics.front().code) + ": " +
                analyzed.diagnostics.front().message;
        return std::nullopt;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Chords.tsx", parsed.root.get(), &analyzed, &map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "behavior_payload");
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
    if (!tessera::compiler::ids::assign_identity(module, "behavior_payload").has_value()) {
        error = "identity assignment failed";
        return std::nullopt;
    }
    return module;
}

} // namespace tessera::test::behavior_payload
