// SPDX-License-Identifier: MIT

// The fixture of the `library_range_controlled` test (#1067, #1069): the real library Range
// (packages/tessera-ui/Range.tsx, text passed in by the emit tool) under a parent that uses it
// controlled and uncontrolled. The emit tool compiles it to `Range.g.hpp` and `Host.g.hpp` at build
// time.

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

namespace tessera::test::range_controlled {

namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

inline constexpr const char* kHost =
    "import { useState } from \"tessera\";\n"
    "import { Range } from \"./Range\";\n"
    "export function Host() {\n"
    "  const [count, setCount] = useState<int>(2);\n"
    "  const [seen, setSeen] = useState<int>(0);\n"
    "  return (\n"
    "    <View>\n"
    "      <Range label=\"volume\" min={0} max={10} controlled={true} value={count}\n"
    "             onChange={(v: int) => setCount(v)} />\n"
    "      <Range label=\"free\" defaultValue={4} onChange={(v: int) => setSeen(v)} />\n"
    "      <Range label=\"off\" disabled={true} defaultValue={4} />\n"
    "      <Text>{count}</Text>\n"
    "      <Text>{seen}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// Compiles both sources through the real front end. Nullopt with `error` set on any diagnostic.
inline std::optional<ir::IrModule> compile(const std::string& range_source, std::string& error) {
    const jsx::ModuleParseResult counter = jsx::parse_module(range_source);
    const jsx::ModuleParseResult host = jsx::parse_module(kHost);
    const jsx::SourceMap counter_map(range_source);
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
        lowering::ModuleSource{"ui/Range.tsx", counter.root.get(), &counter_analyzed, &counter_map},
        lowering::ModuleSource{"ui/Host.tsx", host.root.get(), &host_analyzed, &host_map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "range_controlled");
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
    if (!tessera::compiler::ids::assign_identity(module, "range_controlled").has_value()) {
        error = "identity assignment failed";
        return std::nullopt;
    }
    return module;
}

} // namespace tessera::test::range_controlled
