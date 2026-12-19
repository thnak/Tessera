// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_live_tsx` runtime test (ADR-114, issue #1535): it compiles two
// TSX components through the real front end (parse, analyse, lower, generate the ADR-040 base) and
// writes Orders.g.hpp, Feed.g.hpp and demo_types.hpp into the directory given as argv[1]:
//
//   * Orders reads the built-in LiveHub (status, connected, failures, a keyed topic payload and
//     count, the error cell) and publishes from a handler;
//   * Feed reads a typed topic through an app-declared service (OrderFeed, optional<Order>).
//
// A third source is the shipped sample page samples/live-feed/LiveFeedPage.tsx (argv[2]), which
// reads the same hub and feeds two custom properties to its stylesheet.
//
// The runtime test then compiles those headers and drives them under TestApp. Exit 1 with the first
// diagnostic on any front-end failure.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/compiler/services/manifest_types.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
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

constexpr const char* kOrders =
    "import { useState, useService, useObservable } from \"tessera\";\n"
    "export function Orders() {\n"
    "  const live = useService<LiveHub>();\n"
    "  const status = useObservable(live.status);\n"
    "  const online = useObservable(live.connected);\n"
    "  const tries = useObservable(live.failures);\n"
    "  const latest = useObservable(live.topic(\"orders\"));\n"
    "  const seen = useObservable(live.count(\"orders\"));\n"
    "  const problem = useObservable(live.error);\n"
    "  const [id, setId] = useState<int>(1);\n"
    "  return (\n"
    "    <View onClick={() => { live.publish(\"orders\", `{\"id\":${id}}`); setId(id + 1); }}>\n"
    "      <Text>{status}</Text>\n"
    "      <Text>{online ? \"on\" : \"off\"}</Text>\n"
    "      <Text>{`${tries} tries`}</Text>\n"
    "      <Text>{latest}</Text>\n"
    "      <Text>{`${seen} seen`}</Text>\n"
    "      <Text>{problem}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

constexpr const char* kFeed = "import { useService, useObservable } from \"tessera\";\n"
                              "type Order = { id: int; name: string };\n"
                              "export function Feed() {\n"
                              "  const feed = useService<OrderFeed>();\n"
                              "  const order = useObservable(feed.latest);\n"
                              "  return (\n"
                              "    <View onClick={() => { feed.send(\"seven\"); }}>\n"
                              "      <Text>{order?.name ?? \"none\"}</Text>\n"
                              "      <Text>{order?.id}</Text>\n"
                              "    </View>\n"
                              "  );\n"
                              "}\n";

struct Source {
    std::string path;
    std::string text;
    jsx::ModuleParseResult parsed;
    std::unique_ptr<jsx::SourceMap> map;
    rules::AnalyzedModule analyzed;
};

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        tessera::testing::err()
            << "usage: codegen_live_tsx_emit <out-dir> <samples/live-feed/LiveFeedPage.tsx>\n";
        return 2;
    }
    // The sample page compiles through the same front end, so it cannot rot.
    std::ifstream sample_file(argv[2], std::ios::binary);
    const std::string sample_text((std::istreambuf_iterator<char>(sample_file)),
                                  std::istreambuf_iterator<char>());
    if (sample_text.empty()) {
        tessera::testing::err() << "cannot read " << argv[2] << "\n";
        return 2;
    }
    services::ManifestService feed;
    feed.id = "demo.order_feed";
    feed.name = "OrderFeed";
    feed.cpp_type = "demo::OrderFeed";
    feed.header = "demo/order_feed.hpp";
    feed.methods.push_back({"send", {{"name", "string"}}, "void"});
    feed.observables.push_back({"latest", "optional<Order>"});
    services::ServicesManifest manifest;
    manifest.services.push_back(std::move(feed));

    std::vector<std::unique_ptr<Source>> sources;
    const std::pair<const char*, const char*> inputs[] = {
        {"ui/Orders.tsx", kOrders},
        {"ui/Feed.tsx", kFeed},
        {"ui/LiveFeedPage.tsx", sample_text.c_str()}};
    for (const auto& [path, text] : inputs) {
        auto source = std::make_unique<Source>();
        source->path = path;
        source->text = text;
        source->parsed = jsx::parse_module(source->text);
        if (!source->parsed.ok()) {
            tessera::testing::err() << path << " does not parse\n";
            return 1;
        }
        source->map = std::make_unique<jsx::SourceMap>(source->text);
        source->analyzed = rules::analyze_module(*source->parsed.root, *source->map, {}, nullptr,
                                                 nullptr, &manifest);
        if (source->analyzed.has_errors()) {
            tessera::testing::err()
                << path << " analysis: " << source->analyzed.diagnostics.front().code << ": "
                << source->analyzed.diagnostics.front().message << "\n";
            return 1;
        }
        sources.push_back(std::move(source));
    }
    std::vector<lowering::ModuleSource> modules;
    for (const auto& source : sources) {
        modules.push_back(lowering::ModuleSource{source->path, source->parsed.root.get(),
                                                 &source->analyzed, source->map.get()});
    }
    lowering::ModuleLoweringResult lowered = lowering::lower_project(modules, "demo");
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
