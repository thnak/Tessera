// SPDX-License-Identifier: MIT

// The TSX fixture of the #1728 end-to-end test: a callee whose callback props carry event payload
// records (`(e: PointerEvent) => void`, `(e: KeyEvent) => void`) and a parent that binds them and
// reads the payload fields. The lowered module generates `Pad.g.hpp`/`Host.g.hpp` at build time,
// so the test observes what the generated C++ really does.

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

namespace tessera::test::event_callback {

namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

inline constexpr const char* kPad =
    "import { useState } from \"tessera\";\n"
    "export type PadProps = { onPaint: (e: PointerEvent) => void;\n"
    "                         onKey: (e: KeyEvent) => void };\n"
    "export function Pad({ onPaint, onKey }: PadProps) {\n"
    "  const [hits, setHits] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      <Button onPointerMove={(e) => { setHits(hits + 1); onPaint(e); }}>paint</Button>\n"
    "      <Button onKeyDown={onKey}>key</Button>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

inline constexpr const char* kHost =
    "import { Pad } from \"./Pad\";\n"
    "export function Host() {\n"
    "  const [x, setX] = useState<float>(0);\n"
    "  const [pid, setPid] = useState<int>(0);\n"
    "  const [btn, setBtn] = useState<int>(0);\n"
    "  const [chord, setChord] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      <Pad onPaint={(e: PointerEvent) => { setX(e.x); setPid(e.pointerId); "
    "setBtn(e.button); }}\n"
    "           onKey={(e: KeyEvent) => setChord(e.ctrl && e.key === \"a\" ? 7 : 0)} />\n"
    "      <Text>{x}</Text>\n"
    "      <Text>{pid}</Text>\n"
    "      <Text>{btn}</Text>\n"
    "      <Text>{chord}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// Compiles both sources through the real front end. Nullopt with `error` set on any diagnostic.
inline std::optional<ir::IrModule> compile(std::string& error) {
    const jsx::ModuleParseResult pad = jsx::parse_module(kPad);
    const jsx::ModuleParseResult host = jsx::parse_module(kHost);
    const jsx::SourceMap pad_map(kPad);
    const jsx::SourceMap host_map(kHost);
    if (!pad.ok() || !host.ok()) {
        error = "the fixture does not parse";
        return std::nullopt;
    }
    const rules::AnalyzedModule pad_analyzed =
        rules::analyze_module(*pad.root, pad_map, {}, nullptr, nullptr, nullptr);
    const rules::AnalyzedModule host_analyzed =
        rules::analyze_module(*host.root, host_map, {}, nullptr, nullptr, nullptr);
    for (const rules::AnalyzedModule* analyzed : {&pad_analyzed, &host_analyzed}) {
        if (analyzed->has_errors()) {
            error = std::string("analysis: ") + std::string(analyzed->diagnostics.front().code) +
                    ": " + analyzed->diagnostics.front().message;
            return std::nullopt;
        }
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Pad.tsx", pad.root.get(), &pad_analyzed, &pad_map},
        lowering::ModuleSource{"ui/Host.tsx", host.root.get(), &host_analyzed, &host_map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "event_callback");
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
    if (!tessera::compiler::ids::assign_identity(module, "event_callback").has_value()) {
        error = "identity assignment failed";
        return std::nullopt;
    }
    return module;
}

} // namespace tessera::test::event_callback
