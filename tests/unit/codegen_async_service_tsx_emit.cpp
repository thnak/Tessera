// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_async_service_tsx` runtime test (issue #1524, ADR-104 decision
// 2): it compiles two TSX components whose `useAsyncEffect` awaits a typed service call
// (`Catalog.load`, an `async` manifest method), with `try`/`catch`/`finally`, through the real
// front end and writes `Loader.g.hpp` and `Bare.g.hpp` into the directory given as argv[1]. Exit 1
// with the first diagnostic on any front-end failure.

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

// `Loader` loads item `id`, shows its name, pings, and reports a failure in `status`; the `finally`
// marks the attempt done. A click moves to the next id, which replaces the run.
constexpr const char* kLoader =
    "import { useState, useService, useAsyncEffect } from \"tessera\";\n"
    "export function Loader() {\n"
    "  const api = useService<Catalog>();\n"
    "  const [id, setId] = useState<int>(1);\n"
    "  const [title, setTitle] = useState<string>(\"none\");\n"
    "  const [status, setStatus] = useState<string>(\"idle\");\n"
    "  const [done, setDone] = useState<int>(0);\n"
    "  useAsyncEffect(async () => {\n"
    "    setStatus(\"loading\");\n"
    "    try {\n"
    "      const name = await api.load(id);\n"
    "      setTitle(name);\n"
    "      await api.ping();\n"
    "      setStatus(\"ok\");\n"
    "    } catch (e) {\n"
    "      setStatus(e.message);\n"
    "    } finally {\n"
    "      setDone(2);\n"
    "    }\n"
    "  }, [id]);\n"
    "  return (\n"
    "    <View onClick={() => { setId(id + 1); }}>\n"
    "      <Text>{title}</Text>\n"
    "      <Text>{status}</Text>\n"
    "      <Text>{done}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// `Bare` has no catch: a failing `await` is reported to the host, never thrown into the loop.
constexpr const char* kBare = "import { useState, useService, useAsyncEffect } from \"tessera\";\n"
                              "export function Bare() {\n"
                              "  const api = useService<Catalog>();\n"
                              "  const [id, setId] = useState<int>(3);\n"
                              "  const [title, setTitle] = useState<string>(\"none\");\n"
                              "  const [done, setDone] = useState<int>(0);\n"
                              "  useAsyncEffect(async () => {\n"
                              "    try {\n"
                              "      await api.ping();\n"
                              "    } finally {\n"
                              "      setDone(9);\n"
                              "    }\n"
                              "    const name = await api.load(id);\n"
                              "    setTitle(name);\n"
                              "  }, [id]);\n"
                              "  return (\n"
                              "    <View onClick={() => { setId(1); }}>\n"
                              "      <Text>{title}</Text>\n"
                              "      <Text>{done}</Text>\n"
                              "    </View>\n"
                              "  );\n"
                              "}\n";

// `Fallback` (issue #1524): the `useEffect(() => { void run(); async function run() { ... } })`
// spelling with the optional `onError` callback, so a failed load reaches that callback instead of
// the host.
constexpr const char* kFallback = "import { useState, useService, useEffect } from \"tessera\";\n"
                                  "export function Fallback() {\n"
                                  "  const api = useService<Catalog>();\n"
                                  "  const [id, setId] = useState<int>(1);\n"
                                  "  const [title, setTitle] = useState<string>(\"none\");\n"
                                  "  const [status, setStatus] = useState<string>(\"idle\");\n"
                                  "  useEffect(() => {\n"
                                  "    void run();\n"
                                  "    async function run() {\n"
                                  "      setStatus(\"loading\");\n"
                                  "      const name = await api.load(id);\n"
                                  "      setTitle(name);\n"
                                  "      setStatus(\"ok\");\n"
                                  "    }\n"
                                  "  }, [id], (e) => { setStatus(e.message); });\n"
                                  "  return (\n"
                                  "    <View onClick={() => { setId(id + 1); }}>\n"
                                  "      <Text>{title}</Text>\n"
                                  "      <Text>{status}</Text>\n"
                                  "    </View>\n"
                                  "  );\n"
                                  "}\n";

// `TaskLocal` (issue #1524): `const pending = api.load(id)` binds a lazy Task<string>, then
// `await pending` starts and awaits it inside a try/catch. The binding is outside the try and the
// await inside it, which is the outer-task scope the compiler supports.
constexpr const char* kTaskLocal =
    "import { useState, useService, useAsyncEffect } from \"tessera\";\n"
    "export function TaskLocal() {\n"
    "  const api = useService<Catalog>();\n"
    "  const [id, setId] = useState<int>(1);\n"
    "  const [title, setTitle] = useState<string>(\"none\");\n"
    "  const [status, setStatus] = useState<string>(\"idle\");\n"
    "  useAsyncEffect(async () => {\n"
    "    setStatus(\"loading\");\n"
    "    const pending = api.load(id);\n"
    "    try {\n"
    "      const name = await pending;\n"
    "      setTitle(name);\n"
    "      setStatus(\"ok\");\n"
    "    } catch (e) {\n"
    "      setStatus(e.message);\n"
    "    }\n"
    "  }, [id]);\n"
    "  return (\n"
    "    <View onClick={() => { setId(id + 1); }}>\n"
    "      <Text>{title}</Text>\n"
    "      <Text>{status}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// `Chained` (ADR-124 slice 5): the same awaits written as a service chain in the effect body.
constexpr const char* kChained =
    "import { useState, useService, useAsyncEffect } from \"tessera\";\n"
    "export function Chained() {\n"
    "  const api = useService<Catalog>();\n"
    "  const [id, setId] = useState<int>(1);\n"
    "  const [title, setTitle] = useState<string>(\"none\");\n"
    "  const [status, setStatus] = useState<string>(\"idle\");\n"
    "  useAsyncEffect(async () => {\n"
    "    setStatus(\"loading\");\n"
    "    api.load(id).then(name => setTitle(name)).then(() => setStatus(\"ok\"))\n"
    "      .catch(e => setStatus(e.message));\n"
    "  }, [id]);\n"
    "  return (\n"
    "    <View onClick={() => { setId(id + 1); }}>\n"
    "      <Text>{title}</Text>\n"
    "      <Text>{status}</Text>\n"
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

bool compile(const char* name, const char* source, const services::ServicesManifest& manifest,
             Compiled& out) {
    out.text = source;
    out.parsed = jsx::parse_module(out.text);
    out.map = std::make_unique<jsx::SourceMap>(out.text);
    jsx::DiagnosticSink sink(*out.map, jsx::Limits{});
    if (!out.parsed.ok()) {
        tessera::testing::err() << name << ": the fixture does not parse\n";
        return false;
    }
    // `useAsyncEffect` becomes the async `useEffect` in this pass, before the analysis.
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*out.parsed.root, *out.map, jsx::FrontEndOptions{}, sink);
    for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
        if (diagnostic.severity == jsx::Severity::Error) {
            tessera::testing::err()
                << name << " expansion: " << diagnostic.code << ": " << diagnostic.message << "\n";
            return false;
        }
    }
    out.analyzed = std::make_unique<rules::AnalyzedModule>(rules::analyze_module(
        *out.parsed.root, *out.map, jsx::Limits{}, nullptr, &metrics.call_sites, &manifest));
    if (out.analyzed->has_errors()) {
        tessera::testing::err() << name << " analysis: " << out.analyzed->diagnostics.front().code
                                << ": " << out.analyzed->diagnostics.front().message << "\n";
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_async_service_tsx_emit <out-dir>\n";
        return 2;
    }
    services::ManifestService catalog;
    catalog.id = "demo.catalog";
    catalog.name = "Catalog";
    catalog.cpp_type = "demo::Catalog";
    catalog.header = "demo/async_catalog.hpp";
    services::ManifestMethod load;
    load.name = "load";
    load.params.push_back({"id", "int"});
    load.returns = "string";
    load.async = true;
    services::ManifestMethod ping;
    ping.name = "ping";
    ping.returns = "void";
    ping.async = true;
    catalog.methods.push_back(std::move(load));
    catalog.methods.push_back(std::move(ping));
    services::ServicesManifest manifest;
    manifest.services.push_back(std::move(catalog));

    Compiled loader;
    Compiled bare;
    Compiled fallback;
    Compiled task_local;
    Compiled chained;
    if (!compile("Loader", kLoader, manifest, loader) || !compile("Bare", kBare, manifest, bare) ||
        !compile("Fallback", kFallback, manifest, fallback) ||
        !compile("TaskLocal", kTaskLocal, manifest, task_local) ||
        !compile("Chained", kChained, manifest, chained)) {
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Loader.tsx", loader.parsed.root.get(), loader.analyzed.get(),
                               loader.map.get()},
        lowering::ModuleSource{"ui/Bare.tsx", bare.parsed.root.get(), bare.analyzed.get(),
                               bare.map.get()},
        lowering::ModuleSource{"ui/Fallback.tsx", fallback.parsed.root.get(),
                               fallback.analyzed.get(), fallback.map.get()},
        lowering::ModuleSource{"ui/TaskLocal.tsx", task_local.parsed.root.get(),
                               task_local.analyzed.get(), task_local.map.get()},
        lowering::ModuleSource{"ui/Chained.tsx", chained.parsed.root.get(), chained.analyzed.get(),
                               chained.map.get()}};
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
