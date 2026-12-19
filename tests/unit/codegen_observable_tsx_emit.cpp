// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_observable_tsx` runtime test (ADR-050 open question 6): it
// compiles a TSX component that reads two service observables in render, through the real front end
// (parse, analyse against a services manifest with `observables`, lower, generate the ADR-040
// base), and writes `Header.g.hpp` into the directory given as argv[1]. The runtime test compiles
// that header against a hand-written `demo::Navigator` and drives the observables. Exit 1 with the
// first diagnostic on any front-end failure.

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

constexpr const char* kSource =
    "import { useState, useService, useObservable, useEffect } from \"tessera\";\n"
    "import { useTranslation } from \"react-i18next\";\n"
    "type Person = { name: string; age: int };\n"
    "export function Header() {\n"
    "  const nav = useService<Navigator>();\n"
    "  const title = useObservable(nav.title);\n"
    "  const unread = useObservable(nav.unread);\n"
    "  const tags = useObservable(nav.tags);\n"
    "  const note = useObservable(nav.note);\n"
    "  const person = useObservable(nav.person);\n"
    "  const me = useObservable(nav.me);\n"
    "  const { t } = useTranslation();\n"
    "  // Note: bind::track\n"
    "  useEffect(() => { remember(me.name); }, [me.age]);\n"
    "  // Note: bind::sync\n"
    "  useEffect(() => { remember(title); }, [title]);\n"
    "  const [items, setItems] = useState<string[]>([\"a\", \"b\"]);\n"
    "  return <View><Text>{title}</Text><Text>{`${unread} new`}</Text>\n"
    "    <View>{items.map((item) => <Text key={item}>{`${item}: "
    "${title}`}</Text>)}</View>\n"
    "    <Text>{note ?? \"none\"}</Text><Text>{person?.name ?? \"nobody\"}</Text>\n"
    "    <Text>{person?.age}</Text>\n"
    "    <Text>{t(\"header.stats\", { shown: me.age, total: unread })}</Text>\n"
    "    {tags.map((tag) => <Text key={tag}>{tag}</Text>)}\n"
    "    <VirtualList itemSize={20}>{items.map((row) => <Text "
    "key={row}>{`${row}/${title}`}</Text>)}"
    "</VirtualList></View>;\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_observable_tsx_emit <out-dir>\n";
        return 2;
    }
    services::ManifestService nav;
    nav.id = "demo.nav";
    nav.name = "Navigator";
    nav.cpp_type = "demo::Navigator";
    nav.header = "demo/observable_nav.hpp";
    nav.observables.push_back({"title", "string"});
    nav.observables.push_back({"unread", "int"});
    nav.observables.push_back({"tags", "list<string>"});
    nav.observables.push_back({"note", "optional<string>"});
    nav.observables.push_back({"person", "optional<Person>"});
    nav.observables.push_back({"me", "Person"});
    services::ServicesManifest manifest;
    manifest.services.push_back(std::move(nav));

    const std::string text = kSource;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    if (!parsed.ok()) {
        tessera::testing::err() << "the fixture does not parse\n";
        return 1;
    }
    // The i18n shim pass (`useTranslation` -> `tesseraMessage`, issue #1245): without expansion
    // the analyzer sees the raw `useTranslation` hook and rejects it as unknown.
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
        if (diagnostic.severity == jsx::Severity::Error) {
            tessera::testing::err()
                << "shim: " << diagnostic.code << ": " << diagnostic.message << "\n";
            return 1;
        }
    }
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, {}, nullptr, &metrics.call_sites, &manifest);
    if (analyzed.has_errors()) {
        tessera::testing::err() << "analysis: " << analyzed.diagnostics.front().code << ": "
                                << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Header.tsx", parsed.root.get(), &analyzed, &map}};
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
