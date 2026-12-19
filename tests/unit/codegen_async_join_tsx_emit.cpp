// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_async_join_tsx` runtime test (ADR-124 slice 6): it compiles five
// TSX components (`Promise.all` destructured in an async handler and in a `.then`, a failing `all`,
// a `race`, an `allSettled`) through the real front end and writes `<Name>.g.hpp` into the
// directory given as argv[1]. Exit 1 with the first diagnostic on any front-end failure, or when
// the generated C++ holds a `shared_ptr` (a continuation never owns its component).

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

// `Fan`: `all` over a read and a second read, destructured, with try/catch/finally. `FanChain` is
// the same in a `.then(([name, n]) => ...)`. `FanFail` has a child that fails. `Racer` races two
// reads of different latency. `Settler` settles a failing and a succeeding read.
constexpr const char* kFan =
    "import { useState, useService } from \"tessera\";\n"
    "export function Fan() {\n"
    "  const api = useService<Remote>();\n"
    "  const [status, setStatus] = useState<string>(\"idle\");\n"
    "  const [size, setSize] = useState<int>(0);\n"
    "  const [done, setDone] = useState<int>(0);\n"
    "  const run = async () => {\n"
    "    try {\n"
    "      const [name, n] = await Promise.all([api.load(1), api.count(\"abcd\")]);\n"
    "      setStatus(name);\n"
    "      setSize(n);\n"
    "    } catch (e) {\n"
    "      setStatus(\"failed\");\n"
    "    } finally {\n"
    "      setDone(done + 1);\n"
    "    }\n"
    "  };\n"
    "  return (\n"
    "    <View onClick={run}>\n"
    "      <Text>{status}</Text>\n"
    "      <Text>{size}</Text>\n"
    "      <Text>{done}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

constexpr const char* kFanChain = "import { useState, useService } from \"tessera\";\n"
                                  "export function FanChain() {\n"
                                  "  const api = useService<Remote>();\n"
                                  "  const [status, setStatus] = useState<string>(\"idle\");\n"
                                  "  const [size, setSize] = useState<int>(0);\n"
                                  "  const [done, setDone] = useState<int>(0);\n"
                                  "\n"
                                  "  return (\n"
                                  "    <View onClick={() => {\n"
                                  "      Promise.all([api.load(1), api.count(\"abcd\")])\n"
                                  "        .then(([name, n]) => { setStatus(name); setSize(n); })\n"
                                  "        .catch(e => setStatus(\"failed\"))\n"
                                  "        .finally(() => setDone(done + 1));\n"
                                  "    }}>\n"
                                  "      <Text>{status}</Text>\n"
                                  "      <Text>{size}</Text>\n"
                                  "      <Text>{done}</Text>\n"
                                  "    </View>\n"
                                  "  );\n"
                                  "}\n";

constexpr const char* kFanFail =
    "import { useState, useService } from \"tessera\";\n"
    "export function FanFail() {\n"
    "  const api = useService<Remote>();\n"
    "  const [status, setStatus] = useState<string>(\"idle\");\n"
    "  const [size, setSize] = useState<int>(0);\n"
    "  const [done, setDone] = useState<int>(0);\n"
    "  const run = async () => {\n"
    "    try {\n"
    "      const [name, n] = await Promise.all([api.load(3), api.count(\"abcd\")]);\n"
    "      setStatus(name);\n"
    "      setSize(n);\n"
    "    } catch (e) {\n"
    "      setStatus(\"failed\");\n"
    "    } finally {\n"
    "      setDone(done + 1);\n"
    "    }\n"
    "  };\n"
    "  return (\n"
    "    <View onClick={run}>\n"
    "      <Text>{status}</Text>\n"
    "      <Text>{size}</Text>\n"
    "      <Text>{done}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

constexpr const char* kRacer =
    "import { useState, useService } from \"tessera\";\n"
    "export function Racer() {\n"
    "  const api = useService<Remote>();\n"
    "  const [status, setStatus] = useState<string>(\"idle\");\n"
    "  const [size, setSize] = useState<int>(0);\n"
    "  const [done, setDone] = useState<int>(0);\n"
    "  const run = async () => {\n"
    "    try {\n"
    "      const first = await Promise.race([api.load(2), api.load(1)]);\n"
    "      setStatus(first);\n"
    "    } catch (e) {\n"
    "      setStatus(\"failed\");\n"
    "    }\n"
    "  };\n"
    "  return (\n"
    "    <View onClick={run}>\n"
    "      <Text>{status}</Text>\n"
    "      <Text>{size}</Text>\n"
    "      <Text>{done}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

constexpr const char* kSettler =
    "import { useState, useService } from \"tessera\";\n"
    "export function Settler() {\n"
    "  const api = useService<Remote>();\n"
    "  const [status, setStatus] = useState<string>(\"idle\");\n"
    "  const [size, setSize] = useState<int>(0);\n"
    "  const [done, setDone] = useState<int>(0);\n"
    "  const run = async () => {\n"
    "    const [a, b] = await Promise.allSettled([api.load(3), api.load(1)]);\n"
    "    setStatus(a.ok ? a.value : a.error);\n"
    "    setSize(b.ok ? 1 : 0);\n"
    "    setDone(done + 1);\n"
    "  };\n"
    "  return (\n"
    "    <View onClick={run}>\n"
    "      <Text>{status}</Text>\n"
    "      <Text>{size}</Text>\n"
    "      <Text>{done}</Text>\n"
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
        tessera::testing::err() << "usage: codegen_async_join_tsx_emit <out-dir>\n";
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

    const std::vector<std::pair<std::string, const char*>> components{
        {"Fan", kFan},     {"FanChain", kFanChain}, {"FanFail", kFanFail},
        {"Racer", kRacer}, {"Settler", kSettler},
    };
    std::vector<Compiled> compiled(components.size());
    std::vector<std::string> paths;
    paths.reserve(components.size());
    for (std::size_t i = 0; i < components.size(); ++i) {
        if (!compile(components[i].second, manifest, compiled[i])) {
            return 1;
        }
        paths.push_back("ui/" + components[i].first + ".tsx");
    }
    std::vector<lowering::ModuleSource> sources;
    for (std::size_t i = 0; i < components.size(); ++i) {
        sources.push_back(lowering::ModuleSource{paths[i], compiled[i].parsed.root.get(),
                                                 compiled[i].analyzed.get(),
                                                 compiled[i].map.get()});
    }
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
