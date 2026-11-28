// SPDX-License-Identifier: MIT

// The TSX fixture of the #1069 end-to-end test: a callee with scalar callback props (`(value: int)
// => void`, `(r: float) => void`) and a parent that binds them to its own state. // `Host.g.hpp` at
// build time, so the test observes what the generated C++ really does.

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

namespace tessera::test::scalar_callback {

namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

inline constexpr const char* kCounter =
    "import { useState } from \"tessera\";\n"
    "export type StepperProps = { value?: int; ratio?: float; onChange?: (value: int) => void;\n"
    "                             onRatio?: (r: float) => void };\n"
    "export function Stepper({ value = 0, ratio = 0.5, onChange, onRatio }: StepperProps) {\n"
    "  const [hits, setHits] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      <Text>{value}</Text>\n"
    "      <Button onClick={() => { setHits(hits + 1); onChange(clamp(value + 2, 0, 9));\n"
    "                               onRatio(value); }}><Text>inc</Text></Button>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

inline constexpr const char* kHost =
    "import { Stepper } from \"./Stepper\";\n"
    "export function Host() {\n"
    "  const [count, setCount] = useState<int>(2);\n"
    "  const [ratio, setRatio] = useState<float>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      <Stepper value={count} onChange={(v: int) => setCount(v)}\n"
    "               onRatio={(r: float) => setRatio(r)} />\n"
    "      <Text>{count}</Text>\n"
    "      <Text>{ratio > 1.5 ? \"hi\" : \"lo\"}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// Compiles both sources through the real front end. Nullopt with `error` set on any diagnostic.
inline std::optional<ir::IrModule> compile(std::string& error) {
    const jsx::ModuleParseResult counter = jsx::parse_module(kCounter);
    const jsx::ModuleParseResult host = jsx::parse_module(kHost);
    const jsx::SourceMap counter_map(kCounter);
    const jsx::SourceMap host_map(kHost);
    if (!counter.ok() || !host.ok()) {
        error = "the fixture does not parse";
        return std::nullopt;
    }
    const rules::AnalyzedModule counter_analyzed =
        rules::analyze_module(*counter.root, counter_map, {}, nullptr, nullptr, nullptr);
    const rules::AnalyzedModule host_analyzed =
        rules::analyze_module(*host.root, host_map, {}, nullptr, nullptr, nullptr);
    for (const rules::AnalyzedModule* analyzed : {&counter_analyzed, &host_analyzed}) {
        if (analyzed->has_errors()) {
            error = std::string("analysis: ") + std::string(analyzed->diagnostics.front().code) +
                    ": " + analyzed->diagnostics.front().message;
            return std::nullopt;
        }
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Stepper.tsx", counter.root.get(), &counter_analyzed,
                               &counter_map},
        lowering::ModuleSource{"ui/Host.tsx", host.root.get(), &host_analyzed, &host_map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "scalar_callback");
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
    if (!tessera::compiler::ids::assign_identity(module, "scalar_callback").has_value()) {
        error = "identity assignment failed";
        return std::nullopt;
    }
    return module;
}

} // namespace tessera::test::scalar_callback
