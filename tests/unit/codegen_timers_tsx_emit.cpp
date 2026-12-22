// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_timers_tsx` runtime test (ADR-104, issue #1526): it compiles a
// TSX component whose effects start timers, through the real front end (parse, analyse, lower,
// generate the ADR-040 base), and writes `Ticker.g.hpp` into the directory given as argv[1]. The
// runtime test then compiles that header and drives it with a `ManualClock` and a `TimerQueue`,
// which is the only way to prove the generated arming, restart and cleanup are valid C++ and do
// what the TSX said. Exit 1 with the first diagnostic on any front-end failure.

#include "tessera/compiler/codegen/codegen.hpp"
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

// `ticks` counts the interval; `delay` is the interval's period, so changing it restarts the timer;
// `armed` picks the delay of a one-shot whose handle the effect clears; `done` is set by it.
constexpr const char* kSource =
    "import { useState, useEffect } from \"tessera\";\n"
    "export function Ticker() {\n"
    "  const [ticks, setTicks] = useState<int>(0);\n"
    "  const [delay, setDelay] = useState<int>(1000);\n"
    "  const [armed, setArmed] = useState<bool>(true);\n"
    "  const [done, setDone] = useState<bool>(false);\n"
    "  const bump = () => setTicks((t) => t + 1);\n"
    "  useEffect(() => { setInterval(bump, delay); }, [delay]);\n"
    "  useEffect(() => {\n"
    "    const t = setTimeout(() => setDone(true), armed ? 3000 : 6000);\n"
    "    return () => clearTimeout(t);\n"
    "  }, [armed]);\n"
    "  return (\n"
    "    <View aria-label={done ? \"done\" : \"running\"} onClick={() => { setDelay(500); }}>\n"
    "      <Text>{ticks}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n"
    "export function KeepAlive() {\n"
    "  const [pings, setPings] = useState<int>(0);\n"
    "  const [delay, setDelay] = useState<int>(500);\n"
    "  const ping = () => setPings((p) => p + 1);\n"
    "  useEffect(() => { setInterval(ping, delay, { keepAlive: true }); }, [delay]);\n"
    "  return (\n"
    "    <View onClick={() => { setDelay(500); }}><Text>{pings}</Text></View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_timers_tsx_emit <out-dir>\n";
        return 2;
    }
    const std::string text = kSource;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    if (!parsed.ok()) {
        tessera::testing::err() << "the fixture does not parse\n";
        return 1;
    }
    const rules::AnalyzedModule analyzed = rules::analyze_module(*parsed.root, map);
    if (analyzed.has_errors()) {
        tessera::testing::err() << "analysis: " << analyzed.diagnostics.front().code << ": "
                                << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Ticker.tsx", parsed.root.get(), &analyzed, &map}};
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
