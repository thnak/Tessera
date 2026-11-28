// SPDX-License-Identifier: MIT
//
// The `react-i18next`/`i18next` shim lowering (docs/specs/store-i18n-shims-v1.md sections 4 and 5;
// issue #1046): `useTranslation`, `t(key, values)` and `changeLanguage(tag)` lower to the built-in
// `LocaleService` binding, a `useObservable` read of the locale epoch and the IR `message` (main's
// shape: id plus named arguments; the epoch dependency is the component's `epoch_changed`
// observable) expression. One test per covered API and one per rejected form, as the spec promises.
// The generated C++ is compiled and run by `codegen_i18n_tsx_runtime`.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace eval = tessera::compiler::eval;
namespace ids = tessera::compiler::ids;

// Parse, run the shim pass (through the hook-expansion entry the driver calls), analyse.
struct ShimFile {
    explicit ShimFile(std::string text, const std::set<std::string>* catalog = nullptr)
        : source(std::move(text)),
          parsed(jsx::parse_module(source)),
          map(source),
          sink(map, jsx::Limits{}) {
        if (parsed.root != nullptr) {
            jsx::FrontEndOptions options;
            options.catalog_keys = catalog;
            metrics = jsx::expand_custom_hooks(*parsed.root, map, options, sink);
            analyzed = rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr,
                                             &metrics.call_sites);
        }
    }
    ShimFile(const ShimFile&) = delete;
    ShimFile& operator=(const ShimFile&) = delete;

    [[nodiscard]] std::string first_code() const {
        for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
            if (diagnostic.severity == jsx::Severity::Error) {
                return std::string(diagnostic.code);
            }
        }
        for (const jsx::Diagnostic& diagnostic : analyzed.diagnostics) {
            if (diagnostic.severity == jsx::Severity::Error) {
                return std::string(diagnostic.code);
            }
        }
        return {};
    }
    // The first error's message and suggestion, for the tests that pin the hint.
    [[nodiscard]] std::string first_text() const {
        for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
            if (diagnostic.severity == jsx::Severity::Error) {
                return diagnostic.message + " | " + diagnostic.suggestion;
            }
        }
        return {};
    }
    [[nodiscard]] lowering::ModuleSource module_source() const {
        return lowering::ModuleSource{"ui/Greeter.tsx", parsed.root.get(), &analyzed, &map};
    }

    std::string source;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    jsx::DiagnosticSink sink;
    jsx::ExpansionMetrics metrics;
    rules::AnalyzedModule analyzed;
};

constexpr std::string_view kImports = "import { useState } from \"tessera\";\n"
                                      "import { useTranslation } from \"react-i18next\";\n"
                                      "import { changeLanguage } from \"i18next\";";
constexpr std::string_view kHook = "  const { t } = useTranslation();\n";

std::string app(std::string_view imports, std::string_view body, std::string_view root) {
    return std::string(imports) + "\nexport function Greeter({ who }: { who: string }) {\n" +
           std::string(body) + "  return " + std::string(root) + ";\n}\n";
}

struct Lowered {
    explicit Lowered(std::string text)
        : file(std::move(text)) {
        check(file.parsed.ok(), "parses: " + codes(file.parsed));
        check(file.first_code().empty(), "no error: " + file.first_code());
        const std::vector<lowering::ModuleSource> sources{file.module_source()};
        result = lowering::lower_project(sources, "demo");
        check(result.has_value(), first_message(result));
        if (result) {
            greeter = find_component(*result, "Greeter");
        }
    }
    [[nodiscard]] ir::IrModule module() {
        ir::IrModule out;
        out.name = result->name;
        out.components = std::move(result->components);
        out.bindings = std::move(result->bindings);
        out.stylesheets = std::move(result->stylesheets);
        out.types = std::move(result->types);
        check(ids::assign_identity(out, "demo").has_value(), "identity is assigned");
        return out;
    }
    ShimFile file;
    lowering::ModuleLoweringResult result = std::unexpected(lowering::NodeLoweringErrors{});
    const ir::Component* greeter = nullptr;
};

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

void test_t_lowers_to_a_message_that_depends_on_the_epoch() {
    Lowered lowered(app(kImports, kHook,
                        "<View><Text>{t(\"greeting\", { name: who })}</Text>"
                        "<Text>{t(\"title\")}</Text></View>"));
    check(lowered.greeter != nullptr, "the component lowers");
    if (lowered.greeter == nullptr) {
        return;
    }
    check(lowered.greeter->services.size() == 1 &&
              lowered.greeter->services[0].registry_id == "tessera.locale" &&
              lowered.greeter->services[0].type == "tessera::appfw::LocaleService" &&
              lowered.greeter->services[0].header == "tessera/appfw/i18n_service.hpp",
          "the requirement is the built-in locale service, with no ui/services.json");
    check(lowered.greeter->observables.size() == 1 &&
              lowered.greeter->observables[0].id == "obs::i18nLocaleEpoch" &&
              lowered.greeter->observables[0].member == "epoch_changed" &&
              lowered.greeter->observables[0].type == "int",
          "the read depends on the locale epoch observable");
    const std::string json = describe(*lowered.result);
    check(contains(json, "\"kind\": \"message\"") || contains(json, "\"kind\":\"message\""),
          "the IR carries a message expression");
    check(contains(json, "greeting") && contains(json, "\"name\"") && contains(json, "prop::who"),
          "the id and the named argument are in the IR");
    check(ir::validate(lowered.module()).empty(), "the lowered module validates");
}

void test_count_and_a_numeric_value() {
    Lowered lowered(app(kImports, std::string(kHook) + "  const [n, setN] = useState<int>(3);\n",
                        "<Text>{t(\"items\", { count: n })}</Text>"));
    check(lowered.greeter != nullptr, "a count value lowers");
    if (lowered.greeter != nullptr) {
        check(contains(describe(*lowered.result), "state::n"), "the count reads the state cell");
    }
}

void test_an_aliased_binding_and_the_i18next_t() {
    Lowered renamed(
        app(kImports, "  const { t: tr } = useTranslation();\n", "<Text>{tr(\"title\")}</Text>"));
    check(renamed.greeter != nullptr && renamed.greeter->observables.size() == 1,
          "a renamed t lowers");
    Lowered imported(app("import { t } from \"i18next\";", "", "<Text>{t(\"title\")}</Text>"));
    check(imported.greeter != nullptr && imported.greeter->services.size() == 1 &&
              imported.greeter->observables.size() == 1,
          "the i18next t lowers without useTranslation");
}

void test_change_language_is_a_service_call() {
    Lowered lowered(
        app(kImports, kHook,
            "<View onClick={() => changeLanguage(\"de\")}><Text>{t(\"title\")}</Text></View>"));
    check(lowered.greeter != nullptr && !lowered.greeter->handlers.empty() &&
              !lowered.greeter->handlers[0].actions.empty(),
          "the handler lowers");
    if (lowered.greeter == nullptr || lowered.greeter->handlers.empty()) {
        return;
    }
    const ir::Action& call = lowered.greeter->handlers[0].actions[0];
    check(call.kind == ir::ActionKind::CallService && call.method == "change_language" &&
              call.args.size() == 1,
          "changeLanguage(tag) is a change_language service call");
    // Only changeLanguage: no epoch observable is needed.
    Lowered only(app("import { changeLanguage } from \"i18next\";", "",
                     "<View onClick={() => changeLanguage(who)} />"));
    check(only.greeter != nullptr && only.greeter->services.size() == 1 &&
              only.greeter->observables.empty(),
          "a component that only switches language reads no epoch");
}

void test_change_language_in_an_effect() {
    Lowered lowered(app(kImports,
                        std::string(kHook) +
                            "  // Note: bind::sync\n"
                            "  useEffect(() => { changeLanguage(\"fr\"); }, [changeLanguage]);\n",
                        "<Text>{t(\"title\")}</Text>"));
    check(lowered.greeter != nullptr,
          "an effect body with changeLanguage lowers; it leaves the dependency list");
}

void test_the_i18n_object_changes_the_language() {
    Lowered lowered(app(kImports, "  const { t, i18n } = useTranslation();\n",
                        "<View onClick={() => i18n.changeLanguage(\"de\")}>"
                        "<Text>{t(\"title\")}</Text></View>"));
    check(lowered.greeter != nullptr && !lowered.greeter->handlers.empty() &&
              !lowered.greeter->handlers[0].actions.empty(),
          "i18n.changeLanguage in a handler lowers");
    if (lowered.greeter == nullptr || lowered.greeter->handlers.empty()) {
        return;
    }
    const ir::Action& call = lowered.greeter->handlers[0].actions[0];
    check(call.kind == ir::ActionKind::CallService && call.method == "change_language" &&
              call.args.size() == 1,
          "i18n.changeLanguage(tag) is the same change_language service call");
    Lowered alone(app(kImports, "  const { i18n: lang } = useTranslation();\n",
                      "<View onClick={() => lang.changeLanguage(who)} />"));
    check(alone.greeter != nullptr && alone.greeter->services.size() == 1 &&
              alone.greeter->observables.empty(),
          "an aliased i18n alone binds the service and reads no epoch");
    Lowered effect(app(kImports,
                       "  const { t, i18n } = useTranslation();\n"
                       "  // Note: bind::sync\n"
                       "  useEffect(() => { i18n.changeLanguage(\"fr\"); }, [i18n]);\n",
                       "<Text>{t(\"title\")}</Text>"));
    check(effect.greeter != nullptr,
          "i18n.changeLanguage in an effect lowers; i18n leaves the deps");
}

void test_keys_are_checked_against_the_catalog() {
    const std::set<std::string> catalog{"greeting", "title", "settings.title", "settings.save"};
    const auto source = [](std::string_view key) {
        return app(kImports, kHook, "<Text>{t(\"" + std::string(key) + "\")}</Text>");
    };
    const ShimFile known(source("settings.save"), &catalog);
    check(known.first_code().empty(), "a key of the catalog is accepted: " + known.first_code());
    const ShimFile missing(source("setings.save"), &catalog);
    check(missing.first_code() == "TESSERA_SHIM_FORM", "a missing key is TESSERA_SHIM_FORM");
    check(contains(missing.first_text(), "nearest keys: `settings.save`"),
          "the nearest key is named: " + missing.first_text());
    const ShimFile far(source("zzz"), &catalog);
    check(far.first_code() == "TESSERA_SHIM_FORM" && contains(far.first_text(), "nearest keys:"),
          "a far key is still an error with the closest candidates");
    const std::set<std::string> empty;
    const ShimFile none(source("title"), &empty);
    check(contains(none.first_text(), "the catalog has no keys"), "an empty catalog says so");
    const ShimFile unchecked(source("anything.at.all"));
    check(unchecked.first_code().empty(), "without a catalog the key is only a literal");
    const ShimFile aliased(
        app(kImports, "  const { t: tr } = useTranslation();\n", "<Text>{tr(\"nope\")}</Text>"),
        &catalog);
    check(aliased.first_code() == "TESSERA_SHIM_FORM", "an aliased t is checked too");
}

void test_the_lowered_module_validates() {
    Lowered lowered(app(kImports, kHook, "<Text>{t(\"greeting\", { name: who })}</Text>"));
    if (lowered.greeter != nullptr) {
        check(ir::validate(lowered.module()).empty(), "a message read validates");
    }
}

void test_the_generated_base_reads_the_service() {
    Lowered lowered(app(kImports, kHook, "<Text>{t(\"greeting\", { name: who })}</Text>"));
    if (lowered.greeter == nullptr) {
        return;
    }
    const ir::IrModule module = lowered.module();
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(),
          generated ? "generates" : "generates: " + generated.error().front());
    if (!generated || generated->empty()) {
        return;
    }
    const std::string& text = generated->front().text;
    check(contains(text, "#include \"tessera/appfw/i18n_service.hpp\""),
          "the locale service header is included");
    check(contains(text, "tessera::appfw::LocaleService::message(std::get<tessera::appfw::"
                         "LocaleService*>(services_), \"greeting\", {{\"name\", "),
          "the read is one full-expression over the cached service pointer");
    check(contains(text, "obs_i18nLocaleEpoch_sub_ = obs_i18nLocaleEpoch_->subscribe("),
          "mount subscribes to the epoch");
    check(contains(text, "kBit_obs_i18nLocaleEpoch_"), "the epoch has its own dirty bit");
}

void expect_code(std::string_view what, const std::string& text, std::string_view code) {
    const ShimFile file(text);
    check(file.first_code() == code,
          std::string(what) + ": expected " + std::string(code) + ", got " + file.first_code());
}

void test_rejected_i18n_forms() {
    const auto text = [](std::string_view call) {
        return app(kImports, kHook, "<Text>{" + std::string(call) + "}</Text>");
    };
    expect_code("a non-literal key", text("t(who)"), "TESSERA_SHIM_FORM");
    expect_code("a template key", text("t(`k.${who}`)"), "TESSERA_SHIM_FORM");
    expect_code("a namespace-prefixed key", text("t(\"common:save\")"), "TESSERA_SHIM_FORM");
    expect_code("an empty key", text("t(\"\")"), "TESSERA_SHIM_FORM");
    expect_code("no arguments", text("t()"), "TESSERA_SHIM_FORM");
    expect_code("a default value string", text("t(\"k\", \"Default\", { n: 1 })"),
                "TESSERA_SHIM_FORM");
    expect_code("a values variable", text("t(\"k\", who)"), "TESSERA_SHIM_FORM");
    expect_code("a boolean value", text("t(\"k\", { on: true })"), "TESSERA_SHIM_FORM");
    expect_code("a duplicate value name", text("t(\"k\", { a: 1, a: 2 })"), "TESSERA_SHIM_FORM");
    expect_code("t passed as a value",
                app(kImports, kHook, "<Text>{who.length}</Text>") +
                    "export function Other() {\n  const { t } = useTranslation();\n  const f = t;\n"
                    "  return <View />;\n}\n",
                "TESSERA_SHIM_FORM");
    expect_code("t inside a handler",
                app(kImports, kHook, "<View onClick={() => changeLanguage(t(\"k\"))} />"),
                "TESSERA_SHIM_FORM");
    expect_code("changeLanguage while rendering",
                app(kImports, kHook, "<Text>{changeLanguage(\"de\")}</Text>"), "TESSERA_SHIM_FORM");
    expect_code("changeLanguage with options",
                app(kImports, kHook, "<View onClick={() => changeLanguage(\"de\", who)} />"),
                "TESSERA_SHIM_FORM");
    expect_code("a namespace argument to useTranslation",
                app(kImports, "  const { t } = useTranslation(\"common\");\n", "<View />"),
                "TESSERA_SHIM_FORM");
    expect_code(
        "i18n.language",
        app(kImports, "  const { t, i18n } = useTranslation();\n", "<Text>{i18n.language}</Text>"),
        "TESSERA_SHIM_FORM");
    expect_code(
        "i18n passed as a value",
        app(kImports, "  const { i18n } = useTranslation();\n", "<View onClick={() => i18n} />"),
        "TESSERA_SHIM_FORM");
    expect_code("an unknown member of the useTranslation result",
                app(kImports, "  const { t, ready } = useTranslation();\n", "<View />"),
                "TESSERA_SHIM_FORM");
    expect_code("i18n.changeLanguage while rendering",
                app(kImports, "  const { i18n } = useTranslation();\n",
                    "<Text>{i18n.changeLanguage(\"de\")}</Text>"),
                "TESSERA_SHIM_FORM");
    expect_code("useTranslation without a pattern",
                app(kImports, "  const tr = useTranslation();\n", "<View />"), "TESSERA_SHIM_FORM");
    expect_code(
        "useTranslation in a custom hook",
        std::string(kImports) +
            "\nfunction useLabel() {\n  const { t } = useTranslation();\n  return { t };\n}\n"
            "export function Greeter() { return <View />; }\n",
        "TESSERA_SHIM_FORM");
}

void test_the_coverage_table_is_supported() {
    for (const char* line :
         {"import { useTranslation } from \"react-i18next\";", "import { t } from \"i18next\";",
          "import { changeLanguage } from \"i18next\";"}) {
        const ShimFile file(app(line, "", "<View />"));
        check(file.first_code().empty(), std::string("no PENDING diagnostic for ") + line);
    }
    expect_code("Trans stays unsupported",
                app("import { Trans } from \"react-i18next\";", "", "<View />"),
                "TESSERA_SHIM_UNSUPPORTED");
    expect_code("init stays unsupported", app("import { init } from \"i18next\";", "", "<View />"),
                "TESSERA_SHIM_UNSUPPORTED");
}

} // namespace

int main() {
    test_t_lowers_to_a_message_that_depends_on_the_epoch();
    test_count_and_a_numeric_value();
    test_an_aliased_binding_and_the_i18next_t();
    test_change_language_is_a_service_call();
    test_change_language_in_an_effect();
    test_the_i18n_object_changes_the_language();
    test_keys_are_checked_against_the_catalog();
    test_the_lowered_module_validates();
    test_the_generated_base_reads_the_service();
    test_rejected_i18n_forms();
    test_the_coverage_table_is_supported();
    return finish("shim_i18n");
}
