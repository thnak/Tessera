// SPDX-License-Identifier: MIT

// The TSX fixture of the #1069 end-to-end test: a callee with scalar callback props (`(value: int)
// => void`, `(r: float) => void`, and `(name: string) => void`, #1091), a parent that binds them to
// its own state, wrappers that hand them on, and (ADR-162) a callback of several values. The card
// components cover the nullable record prop. The test compiles it to `Host.g.hpp`
// at build time, so it observes what the generated C++ really does.

#pragma once

#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <iterator>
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
    "                             onRatio?: (r: float) => void;\n"
    "                             onName?: (name: string) => void;\n"
    "                             onPick?: (id: string, index: int, on: bool) => void };\n"
    "export function Stepper({ value = 0, ratio = 0.5, onChange, onRatio, onName,\n"
    "                          onPick }: StepperProps) {\n"
    "  const [hits, setHits] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      <Text>{value}</Text>\n"
    "      <Button onClick={() => { setHits(hits + 1); onChange(clamp(value + 2, 0, 9));\n"
    "                               onRatio(value); onName(`n${value}`);\n"
    "                               onPick(`id${value}`, value + 7, true); "
    "}}><Text>inc</Text></Button>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

inline constexpr const char* kHost =
    "import { Stepper } from \"./Stepper\";\n"
    "export function Host() {\n"
    "  const [count, setCount] = useState<int>(2);\n"
    "  const [ratio, setRatio] = useState<float>(0);\n"
    "  const [name, setName] = useState(\"none\");\n"
    "  const [picked, setPicked] = useState(\"unpicked\");\n"
    "  return (\n"
    "    <View>\n"
    "      <Stepper value={count} onChange={(v: int) => setCount(v)}\n"
    "               onRatio={(r: float) => setRatio(r)} onName={(n: string) => setName(n)}\n"
    "               onPick={(id: string, index: int) => setPicked(`${id}@${index}`)} />\n"
    "      <Text>{picked}</Text>\n"
    "      <Text>{name}</Text>\n"
    "      <Text>{count}</Text>\n"
    "      <Text>{ratio > 1.5 ? \"hi\" : \"lo\"}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// Un-annotated parameters take the callee's prop types; a callback prop is handed on whole.
inline constexpr const char* kInfer =
    "import { useState } from \"tessera\";\n"
    "import { Stepper } from \"./Stepper\";\n"
    "export type InferProps = { onPick?: (id: string, index: int, on: bool) => void };\n"
    "export function Infer({ onPick }: InferProps) {\n"
    "  const [seen, setSeen] = useState(\"-\");\n"
    "  const [count, setCount] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      <Stepper onPick={(id, index, on) => setSeen(`${id}/${index}/${on}`)}\n"
    "               onChange={(v) => setCount(v)} />\n"
    "      <Stepper onPick={onPick} />\n"
    "      <Text>{seen}</Text>\n"
    "      <Text>{`count ${count}`}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// An omittable record prop is nullable: omitted is null, not a default record.
inline constexpr const char* kCard = "export type User = { name: string };\n"
                                     "export function Card({ user }: { user?: User }) {\n"
                                     "  return (\n"
                                     "    <View>\n"
                                     "      <Text>{user?.name ?? \"nobody\"}</Text>\n"
                                     "      {user !== null && <Text>present</Text>}\n"
                                     "    </View>\n"
                                     "  );\n"
                                     "}\n";

inline constexpr const char* kCards = "import { Card } from \"./Card\";\n"
                                      "export function Cards() {\n"
                                      "  return (\n"
                                      "    <View>\n"
                                      "      <Card />\n"
                                      "      <Card user={{ name: \"ann\" }} />\n"
                                      "    </View>\n"
                                      "  );\n"
                                      "}\n";

inline constexpr const char* kWrap =
    "import { useState } from \"tessera\";\n"
    "import { Stepper } from \"./Stepper\";\n"
    "export type WrapProps = { onName?: (name: string) => void };\n"
    "export function Wrap({ onName }: WrapProps) {\n"
    "  const [pings, setPings] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      <Stepper onName={onName} onChange={() => setPings(pings + 1)} />\n"
    "      <Text>{`pings ${pings}`}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// Compiles the sources through the real front end. Nullopt with `error` set on any diagnostic.
inline std::optional<ir::IrModule> compile(std::string& error) {
    struct Source {
        const char* file;
        const char* text;
    };
    const Source files[] = {{"ui/Stepper.tsx", kCounter}, {"ui/Host.tsx", kHost},
                            {"ui/Wrap.tsx", kWrap},       {"ui/Infer.tsx", kInfer},
                            {"ui/Card.tsx", kCard},       {"ui/Cards.tsx", kCards}};
    std::vector<jsx::ModuleParseResult> parsed;
    std::vector<jsx::SourceMap> maps;
    std::vector<rules::AnalyzedModule> analyzed;
    parsed.reserve(std::size(files));
    maps.reserve(std::size(files));
    analyzed.reserve(std::size(files));
    std::vector<lowering::ModuleSource> sources;
    for (const Source& source : files) {
        parsed.push_back(jsx::parse_module(source.text));
        maps.emplace_back(source.text);
        if (!parsed.back().ok()) {
            error = std::string(source.file) + " does not parse";
            return std::nullopt;
        }
        analyzed.push_back(
            rules::analyze_module(*parsed.back().root, maps.back(), {}, nullptr, nullptr, nullptr));
        if (analyzed.back().has_errors()) {
            error = std::string("analysis: ") +
                    std::string(analyzed.back().diagnostics.front().code) + ": " +
                    analyzed.back().diagnostics.front().message;
            return std::nullopt;
        }
        sources.push_back(lowering::ModuleSource{source.file, parsed.back().root.get(),
                                                 &analyzed.back(), &maps.back()});
    }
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
