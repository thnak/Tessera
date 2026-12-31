// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_async_chain_tsx` runtime test (ADR-124): it compiles three TSX
// components (a `.then`/`.catch`/`.finally` chain over an idempotent read, a chain over a
// non-idempotent write, an `async` handler with `try`/`catch`/`finally`) through the real front end
// and writes `Reader.g.hpp`, `Saver.g.hpp` and `Runner.g.hpp` into the directory given as argv[1].
// Exit 1 with the first diagnostic on any front-end failure, or when the generated C++ holds a
// `shared_ptr` (a continuation never owns its component).

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/compiler/services/manifest_types.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <memory>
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

// `Reader`: a click bumps `id`, loads it (idempotent read), asks `count` for the length of the name
// (a second step whose value the next `.then` receives) and sets state; the error route shows the
// message and the `.finally` counts the attempt.
constexpr const char* kReader = "import { useState, useService } from \"tessera\";\n"
                                "export function Reader() {\n"
                                "  const api = useService<Remote>();\n"
                                "  const [id, setId] = useState<int>(0);\n"
                                "  const [size, setSize] = useState<int>(0);\n"
                                "  const [status, setStatus] = useState<string>(\"idle\");\n"
                                "  const [done, setDone] = useState<int>(0);\n"
                                "  return (\n"
                                "    <View onClick={() => {\n"
                                "      setId(id + 1);\n"
                                "      api.load(id + 1)\n"
                                "        .then(name => api.count(name))\n"
                                "        .then(n => { setSize(n); setStatus(\"ok\"); })\n"
                                "        .catch(e => setStatus(e.message))\n"
                                "        .finally(() => setDone(done + 1));\n"
                                "    }}>\n"
                                "      <Text>{size}</Text>\n"
                                "      <Text>{status}</Text>\n"
                                "      <Text>{done}</Text>\n"
                                "    </View>\n"
                                "  );\n"
                                "}\n";

// `Saver` chains a non-idempotent write: a second click while it runs is ignored.
constexpr const char* kSaver = "import { useState, useService } from \"tessera\";\n"
                               "export function Saver() {\n"
                               "  const api = useService<Remote>();\n"
                               "  const [status, setStatus] = useState<string>(\"idle\");\n"
                               "  const [done, setDone] = useState<int>(0);\n"
                               "  return (\n"
                               "    <View onClick={() => {\n"
                               "      api.save(1)\n"
                               "        .then(r => setStatus(r))\n"
                               "        .catch(e => setStatus(e.message))\n"
                               "        .finally(() => setDone(done + 1));\n"
                               "    }}>\n"
                               "      <Text>{status}</Text>\n"
                               "      <Text>{done}</Text>\n"
                               "    </View>\n"
                               "  );\n"
                               "}\n";

// `Runner` is an `async` handler with `try`/`catch`/`finally`; `load(3)` fails.
constexpr const char* kRunner = "import { useState, useService } from \"tessera\";\n"
                                "export function Runner() {\n"
                                "  const api = useService<Remote>();\n"
                                "  const [status, setStatus] = useState<string>(\"idle\");\n"
                                "  const [done, setDone] = useState<int>(0);\n"
                                "  const run = async () => {\n"
                                "    try {\n"
                                "      const name = await api.load(3);\n"
                                "      setStatus(name);\n"
                                "    } catch (e) {\n"
                                "      setStatus(e.message);\n"
                                "    } finally {\n"
                                "      setDone(done + 1);\n"
                                "    }\n"
                                "  };\n"
                                "  return (\n"
                                "    <View onClick={run}>\n"
                                "      <Text>{status}</Text>\n"
                                "      <Text>{done}</Text>\n"
                                "    </View>\n"
                                "  );\n"
                                "}\n";

// `Folder` keys a resource by `id` (ADR-124 decision 1.7): `open` loads with it, so a response for
// an id the component has left is dropped; `move` changes the id itself between two steps.
constexpr const char* kFolder =
    "import { useState, useService, useResource } from \"tessera\";\n"
    "export function Folder() {\n"
    "  const api = useService<Remote>();\n"
    "  const [id, setId] = useState<int>(1);\n"
    "  const [status, setStatus] = useState<string>(\"idle\");\n"
    "  const [done, setDone] = useState<int>(0);\n"
    "  const feed = useResource(api.load, { id });\n"
    "  const open = async () => {\n"
    "    try {\n"
    "      const name = await api.load(id);\n"
    "      setStatus(name);\n"
    "    } catch (e) {\n"
    "      setStatus(e.message);\n"
    "    } finally {\n"
    "      setDone(done + 1);\n"
    "    }\n"
    "  };\n"
    "  const move = async () => {\n"
    "    try {\n"
    "      await api.load(id);\n"
    "      setId(id + 1);\n"
    "      const length = await api.count(\"moved\");\n"
    "      setDone(length);\n"
    "    } catch (e) {\n"
    "      setStatus(e.message);\n"
    "    }\n"
    "  };\n"
    "  return (\n"
    "    <View onClick={open}>\n"
    "      <Text>{status}</Text>\n"
    "      <Text>{done}</Text>\n"
    "      <Text>{feed.status}</Text>\n"
    "      <View onClick={() => setId(id + 1)}><Text>next</Text></View>\n"
    "      <View onClick={move}><Text>move</Text></View>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// `Rows`: async handlers with values of their own (the event's text, the row of a list) that are
// gone by the time the run resumes.
constexpr const char* kRows =
    "import { useState, useService } from \"tessera\";\n"
    "export function Rows() {\n"
    "  const api = useService<Remote>();\n"
    "  const [ids, setIds] = useState<int[]>([5, 7]);\n"
    "  const [status, setStatus] = useState<string>(\"idle\");\n"
    "  const [size, setSize] = useState<int>(0);\n"
    "  const rename = async (e: TextChangeEvent) => {\n"
    "    try {\n"
    "      const n = await api.count(e.value);\n"
    "      setSize(n);\n"
    "      setStatus(e.value);\n"
    "    } catch (err) {\n"
    "      setStatus(err.message);\n"
    "    }\n"
    "  };\n"
    "  return (\n"
    "    <View>\n"
    "      <Text>{status}</Text>\n"
    "      <Text>{size}</Text>\n"
    "      <TextInput onChange={rename} />\n"
    "      {ids.map(n => (\n"
    "        <View key={n} onClick={() => api.load(n).then(name => setStatus(name))\n"
    "            .catch(err => setStatus(err.message))}>\n"
    "          <Text>{n}</Text>\n"
    "        </View>\n"
    "      ))}\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

namespace {

struct Compiled {
    std::string text;
    jsx::ModuleParseResult parsed;
    std::unique_ptr<jsx::SourceMap> map;
    std::unique_ptr<rules::AnalyzedModule> analyzed;
};

bool compile(const char* source, const services::ServicesManifest& manifest, Compiled& out) {
    out.text = source;
    out.parsed = jsx::parse_module(out.text);
    out.map = std::make_unique<jsx::SourceMap>(out.text);
    jsx::DiagnosticSink sink(*out.map, jsx::Limits{});
    if (!out.parsed.ok()) {
        tessera::testing::err() << "the fixture does not parse\n";
        return false;
    }
    // The custom-hook expansion runs before the analysis, as in the project pipeline.
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*out.parsed.root, *out.map, jsx::FrontEndOptions{}, sink);
    for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
        if (diagnostic.severity == jsx::Severity::Error) {
            tessera::testing::err()
                << "expansion: " << diagnostic.code << ": " << diagnostic.message << "\n";
            return false;
        }
    }
    out.analyzed = std::make_unique<rules::AnalyzedModule>(rules::analyze_module(
        *out.parsed.root, *out.map, jsx::Limits{}, nullptr, &metrics.call_sites, &manifest));
    if (out.analyzed->has_errors()) {
        tessera::testing::err() << "analysis: " << out.analyzed->diagnostics.front().code << ": "
                                << out.analyzed->diagnostics.front().message << "\n";
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_async_chain_tsx_emit <out-dir>\n";
        return 2;
    }
    services::ManifestService remote;
    remote.id = "demo.remote";
    remote.name = "Remote";
    remote.cpp_type = "demo::Remote";
    remote.header = "demo/async_remote.hpp";
    services::ManifestMethod load;
    load.name = "load";
    load.params.push_back({"id", "int"});
    load.returns = "string";
    load.async = true;
    load.idempotent = true;
    services::ManifestMethod count;
    count.name = "count";
    count.params.push_back({"text", "string"});
    count.returns = "int";
    count.async = true;
    count.idempotent = true;
    services::ManifestMethod save;
    save.name = "save";
    save.params.push_back({"id", "int"});
    save.returns = "string";
    save.async = true;
    remote.methods.push_back(std::move(load));
    remote.methods.push_back(std::move(count));
    remote.methods.push_back(std::move(save));
    services::ServicesManifest manifest;
    manifest.services.push_back(std::move(remote));

    Compiled reader;
    Compiled saver;
    Compiled runner;
    Compiled folder;
    Compiled rows;
    if (!compile(kReader, manifest, reader) || !compile(kSaver, manifest, saver) ||
        !compile(kRunner, manifest, runner) || !compile(kFolder, manifest, folder) ||
        !compile(kRows, manifest, rows)) {
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Reader.tsx", reader.parsed.root.get(), reader.analyzed.get(),
                               reader.map.get()},
        lowering::ModuleSource{"ui/Saver.tsx", saver.parsed.root.get(), saver.analyzed.get(),
                               saver.map.get()},
        lowering::ModuleSource{"ui/Runner.tsx", runner.parsed.root.get(), runner.analyzed.get(),
                               runner.map.get()},
        lowering::ModuleSource{"ui/Folder.tsx", folder.parsed.root.get(), folder.analyzed.get(),
                               folder.map.get()},
        lowering::ModuleSource{"ui/Rows.tsx", rows.parsed.root.get(), rows.analyzed.get(),
                               rows.map.get()}};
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
        if (file.text.find("shared_ptr") != std::string::npos) {
            tessera::testing::err() << file.path << ": generated code holds a shared_ptr\n";
            return 1;
        }
        tessera::detail::write_if_changed(std::filesystem::path(argv[1]) / file.path, file.text);
    }
    return 0;
}
