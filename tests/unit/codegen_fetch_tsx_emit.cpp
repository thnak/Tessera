// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_fetch_tsx` runtime test (ADR-075, issue #1525): compiles TSX
// `fetch` chains through the real front end, with a declared base URL, and writes the generated
// module into argv[1]. Exit 1 with the first diagnostic on any front-end failure.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/compiler/services/manifest_types.hpp"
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
namespace services = tessera::compiler::services;

// `Items` loads a list of records in an effect (the URL carries a prop) and posts on a click.
constexpr const char* kItems =
    "import { useState, useAsyncEffect } from \"tessera\";\n"
    "type Item = { id: int; name: string; note: string | null };\n"
    "export function Items({ folder }: { folder: string }) {\n"
    "  const [items, setItems] = useState<Item[]>([]);\n"
    "  const [status, setStatus] = useState<string>(\"idle\");\n"
    "  const [draft, setDraft] = useState<string>(\"new\");\n"
    "  useAsyncEffect(async () => {\n"
    "    setStatus(\"loading\");\n"
    "    fetch(`https://api.example/folders/${folder}/items`, { headers: { \"Accept\": "
    "\"application/json\" } })\n"
    "      .then(r => r.json<Item[]>())\n"
    "      .then(found => setItems(found))\n"
    "      .then(() => setStatus(\"ok\"))\n"
    "      .catch(e => setStatus(e.message));\n"
    "  }, [folder]);\n"
    "  return (\n"
    "    <View onClick={() => fetch(\"https://api.example/items\", { method: \"POST\", body: "
    "draft })\n"
    "        .then(r => r.text()).then(t => setStatus(t)).catch(e => setStatus(e.message))}>\n"
    "      <Text>{items.length}</Text>\n"
    "      <Text>{status}</Text>\n"
    "      <View onClick={async () => {\n"
    "        try {\n"
    "          const found = await fetch(\"https://api.example/items\").then(r => "
    "r.json<Item[]>());\n"
    "          setItems(found);\n"
    "          await fetch(\"https://api.example/log\", { method: \"POST\", body: draft })\n"
    "            .then(r => r.text());\n"
    "          setStatus(\"awaited\");\n"
    "        } catch (e) { setStatus(e.message); }\n"
    "      }}>\n"
    "        <Text>go</Text>\n"
    "      </View>\n"
    "    </View>\n"
    "  );\n"
    "}\n"
    "export function Pair() {\n"
    "  const [answer, setAnswer] = useState<string>(\"none\");\n"
    "  const [count, setCount] = useState<int>(0);\n"
    "  return (\n"
    "    <View onClick={async () => {\n"
    "      try {\n"
    "        const [names, note] = await Promise.all([\n"
    "          fetch(\"https://api.example/names\").then(r => r.json<string[]>()),\n"
    "          fetch(\"https://api.example/note\").then(r => r.text())]);\n"
    "        setCount(names.length);\n"
    "        setAnswer(note);\n"
    "      } catch (e) { setAnswer(e.message); }\n"
    "    }}>\n"
    "      <Text>{count}</Text>\n"
    "      <Text>{answer}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n"
    "export function Ping() {\n"
    "  const [answer, setAnswer] = useState<string>(\"none\");\n"
    "  useAsyncEffect(async () => {\n"
    "    try {\n"
    "      const text = await fetch(\"https://api.example/ping\").then(r => r.text());\n"
    "      setAnswer(text);\n"
    "    } catch (e) { setAnswer(e.message); }\n"
    "  }, []);\n"
    "  return (<View><Text>{answer}</Text></View>);\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_fetch_tsx_emit <out-dir>\n";
        return 2;
    }
    services::ServicesManifest manifest;
    manifest.fetch_bases = {"https://api.example"};

    const std::string text = kItems;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    jsx::SourceMap map(text);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    if (!parsed.ok()) {
        tessera::testing::err() << "the fixture does not parse\n";
        return 1;
    }
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    const rules::AnalyzedModule analyzed = rules::analyze_module(
        *parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites, &manifest);
    if (analyzed.has_errors()) {
        tessera::testing::err() << "analysis: " << analyzed.diagnostics.front().code << ": "
                                << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Items.tsx", parsed.root.get(), &analyzed, &map}};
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
