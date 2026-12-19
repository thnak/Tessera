// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_i18n_tsx` runtime test (issue #1046): it compiles a TSX component
// that reads `t()` through the `react-i18next` shim, via the real front end (parse, shim pass,
// analyse, lower, generate the ADR-040 base), and writes `Greeter.g.hpp` into the directory given
// as argv[1]. The runtime test compiles that header against a real `tessera::appfw::LocaleService`
// and switches the language. Exit 1 with the first diagnostic on any front-end failure.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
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

// Three render reads, `i18n.language` (#1107), and a handler that reads `t()` into state (#1106).
constexpr const char* kSource =
    "import { useState } from \"tessera\";\n"
    "import { useTranslation } from \"react-i18next\";\n"
    "import { changeLanguage } from \"i18next\";\n"
    "export function Greeter() {\n"
    "  const { t, i18n } = useTranslation();\n"
    "  const [note, setNote] = useState<string>(\"\");\n"
    "  return <View onClick={() => changeLanguage(\"de\")}>\n"
    "    <Text>{t(\"greeting\", { name: \"Ada\" })}</Text>\n"
    "    <Text>{t(\"items\", { count: 3 })}</Text>\n"
    "    <Text>{t(\"title\")}</Text>\n"
    "    <Text>{i18n.language}</Text>\n"
    "    <Text>{note}</Text>\n"
    "    <View onClick={() => setNote(t(\"greeting\", { name: \"Bob\" }))} />\n"
    "  </View>;\n"
    "}\n"
    // ADR-116: a namespace, a `const` key, a context, an ordinal and an `ns:key`.
    "const SAVE = \"save\";\n"
    "export function Labelled() {\n"
    "  const { t } = useTranslation(\"common\");\n"
    "  const label = \"cancel\";\n"
    "  return <View>\n"
    "    <Text>{t(SAVE)}</Text>\n"
    "    <Text>{t(label)}</Text>\n"
    "    <Text>{t(\"friend\", { context: \"male\" })}</Text>\n"
    "    <Text>{t(\"rank\", { ordinal: true, count: 2 })}</Text>\n"
    "    <Text>{t(\"other:hello\")}</Text>\n"
    "  </View>;\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_i18n_tsx_emit <out-dir>\n";
        return 2;
    }

    const std::string text = kSource;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    if (!parsed.ok()) {
        tessera::testing::err() << "the fixture does not parse\n";
        return 1;
    }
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
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    if (analyzed.has_errors()) {
        tessera::testing::err() << "analysis: " << analyzed.diagnostics.front().code << ": "
                                << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Greeter.tsx", parsed.root.get(), &analyzed, &map}};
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