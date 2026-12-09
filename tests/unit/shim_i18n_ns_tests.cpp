// SPDX-License-Identifier: MIT
//
// The i18n shim's namespaces, typed keys and default values (docs/specs/store-i18n-shims-v1.md
// section 4.3, ADR-106, issue #1530): `ns:key`, `useTranslation("ns")`, the `ns` and `defaultValue`
// options, a prop typed as a union of literals expanding into one message per literal, and the
// default text of a key the catalog lacks.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lowering_module_test;

struct File {
    explicit File(std::string text, const std::set<std::string>* catalog = nullptr,
                  std::set<std::string>* used = nullptr)
        : source(std::move(text)),
          parsed(jsx::parse_module(source)),
          map(source),
          sink(map, jsx::Limits{}) {
        if (parsed.root != nullptr) {
            jsx::FrontEndOptions options;
            options.catalog_keys = catalog;
            options.used_catalog_keys = used;
            metrics = jsx::expand_custom_hooks(*parsed.root, map, options, sink);
            analyzed = rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr,
                                             &metrics.call_sites);
        }
    }
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    [[nodiscard]] std::string error() const {
        for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
            if (diagnostic.severity == jsx::Severity::Error) {
                return std::string(diagnostic.code) + ": " + diagnostic.message + " | " +
                       diagnostic.suggestion;
            }
        }
        for (const jsx::Diagnostic& diagnostic : analyzed.diagnostics) {
            if (diagnostic.severity == jsx::Severity::Error) {
                return std::string(diagnostic.code) + ": " + diagnostic.message;
            }
        }
        return {};
    }
    // The module lowered and described, or the error text.
    [[nodiscard]] std::string json() {
        const std::vector<lowering::ModuleSource> sources{
            lowering::ModuleSource{"ui/Greeter.tsx", parsed.root.get(), &analyzed, &map}};
        auto result = lowering::lower_project(sources, "demo");
        check(result.has_value(), first_message(result));
        return result ? describe(*result) : std::string();
    }

    std::string source;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    jsx::DiagnosticSink sink;
    jsx::ExpansionMetrics metrics;
    rules::AnalyzedModule analyzed;
};

constexpr std::string_view kImports = "import { useTranslation } from \"react-i18next\";\n";

std::string greeter(std::string_view hook, std::string_view body) {
    return std::string(kImports) + "export function Greeter({ who }: { who: string }) {\n" +
           std::string(hook) + "  return <Text>" + std::string(body) + "</Text>;\n}\n";
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

constexpr std::string_view kT = "  const { t } = useTranslation();\n";

void test_a_namespace_prefix_is_a_flat_dotted_id() {
    std::set<std::string> used;
    const std::set<std::string> catalog{"common.save"};
    File file(greeter(kT, "{t(\"common:save\")}"), &catalog, &used);
    check(file.error().empty(), "ns:key is accepted: " + file.error());
    check(used == std::set<std::string>{"common.save"}, "the used key is the dotted id");
    check(contains(file.json(), "common.save"), "the IR message carries the dotted id");
    const File missing(greeter(kT, "{t(\"common:cancel\")}"), &catalog);
    check(contains(missing.error(), "common.cancel") && contains(missing.error(), "common.save"),
          "a missing namespaced key names the id and the nearest: " + missing.error());
    const File bad(greeter(kT, "{t(\":save\")}"));
    check(!bad.error().empty(), "an empty namespace is rejected");
}

void test_use_translation_sets_the_default_namespace() {
    std::set<std::string> used;
    const std::set<std::string> catalog{"common.save", "auth.login", "shared.ok"};
    File file(greeter("  const { t } = useTranslation(\"common\");\n",
                      "{t(\"save\")}{t(\"auth:login\")}{t(\"ok\", { ns: \"shared\" })}"),
              &catalog, &used);
    check(file.error().empty(), "namespaces resolve: " + file.error());
    check(used == catalog, "default, prefixed and option namespaces all resolve");
    File first(
        greeter("  const { t } = useTranslation([\"common\", \"auth\"]);\n", "{t(\"save\")}"),
        &catalog);
    check(first.error().empty(), "an array uses its first namespace: " + first.error());
    const File bad(
        greeter("  const { t } = useTranslation([\"common\", who]);\n", "{t(\"save\")}"));
    check(!bad.error().empty(), "a namespace array holds literals");
    const File empty(greeter("  const { t } = useTranslation([]);\n", "{t(\"save\")}"));
    check(!empty.error().empty(), "an empty namespace array is rejected");
}

constexpr std::string_view kRow = "import { useTranslation } from \"react-i18next\";\n"
                                  "type Label = \"save\" | \"cancel\";\n"
                                  "type RowProps = { labelKey: Label; who: string };\n"
                                  "export function Greeter({ labelKey, who }: RowProps) {\n"
                                  "  const { t } = useTranslation(\"common\");\n"
                                  "  return <Text>{t(labelKey, { name: who })}</Text>;\n}\n";

void test_a_union_typed_key_expands_to_one_message_per_literal() {
    std::set<std::string> used;
    const std::set<std::string> catalog{"common.save", "common.cancel"};
    File file{std::string(kRow), &catalog, &used};
    check(file.error().empty(), "a typed key is accepted: " + file.error());
    check(used == catalog, "every literal of the union is a used key");
    const std::string json = file.json();
    check(contains(json, "common.save") && contains(json, "common.cancel") &&
              contains(json, "conditional"),
          "the IR holds both messages under a conditional");
    const std::set<std::string> partial{"common.save"};
    const File missing{std::string(kRow), &partial};
    check(contains(missing.error(), "common.cancel"),
          "a literal outside the catalog is named: " + missing.error());
}

void test_a_typed_key_through_props_and_an_inline_union() {
    const File file(std::string(kImports) +
                    "export function Greeter(props: { k: \"a\" | \"b\" | \"c\" }) {\n" +
                    std::string(kT) + "  return <Text>{t(props.k)}</Text>;\n}\n");
    check(file.error().empty(), "props.k with an inline union: " + file.error());
    const File wide(std::string(kImports) + "export function Greeter(props: { k: string }) {\n" +
                    std::string(kT) + "  return <Text>{t(props.k)}</Text>;\n}\n");
    check(contains(wide.error(), "union of string literals"),
          "a plain string prop is still rejected with the hint: " + wide.error());
    std::string members = "\"k0\"";
    for (int i = 1; i < 70; ++i) {
        members += " | \"k" + std::to_string(i) + "\"";
    }
    const File big(std::string(kImports) + "export function Greeter(props: { k: " + members +
                   " }) {\n" + std::string(kT) + "  return <Text>{t(props.k)}</Text>;\n}\n");
    check(contains(big.error(), "alternatives"),
          "a union above the cap is rejected: " + big.error());
}

void test_a_default_value_stands_in_for_a_key_the_catalog_lacks() {
    const std::set<std::string> catalog{"known"};
    File plain(greeter(kT, "{t(\"missing\", \"Hello\")}"), &catalog);
    check(plain.error().empty(), "a default makes the missing key valid: " + plain.error());
    const std::string json = plain.json();
    check(contains(json, "Hello") && !contains(json, "\"message\""),
          "the default is the literal text, not a message read");
    File interpolated(greeter(kT, "{t(\"missing\", \"Hi {{name}}!\", { name: who })}"), &catalog);
    check(interpolated.error().empty(), "interpolation in a default: " + interpolated.error());
    check(contains(interpolated.json(), "Hi "), "the template carries the text");
    File option(greeter(kT, "{t(\"missing\", { defaultValue: \"Hey\" })}"), &catalog);
    check(option.error().empty() && contains(option.json(), "Hey"),
          "the defaultValue option works: " + option.error());
    File third(greeter(kT, "{t(\"missing\", { n: 1 }, \"Third\")}"), &catalog);
    check(third.error().empty(), "a default after the values: " + third.error());
    std::set<std::string> used;
    File present(greeter(kT, "{t(\"known\", \"Ignored\")}"), &catalog, &used);
    check(present.error().empty() && used.count("known") == 1 &&
              !contains(present.json(), "Ignored"),
          "a key in the catalog reads the catalog, not the default");
    const File nameless(greeter(kT, "{t(\"missing\", \"Hi {{who}}\")}"), &catalog);
    check(contains(nameless.error(), "{{who}}"), "an unmatched placeholder is named");
    const File nodefault(greeter(kT, "{t(\"missing\")}"), &catalog);
    check(contains(nodefault.error(), "not in the default-locale catalog"),
          "without a default the key stays an error");
    File unchecked(greeter(kT, "{t(\"anything\", \"Dflt\")}"));
    check(unchecked.error().empty() && contains(unchecked.json(), "anything"),
          "without a catalog the key is read as a message");
}

void test_unsupported_options_and_bad_option_values() {
    for (const char* call :
         {"t(\"k\", { returnObjects: 1 })", "t(\"k\", { lng: \"fr\" })", "t(\"k\", { ns: who })",
          "t(\"k\", { defaultValue: who })", "t(\"k\", \"A\", { defaultValue: \"B\" })",
          "t(\"k\", { n: 1 }, { m: 2 })", "t(\"k\", \"A\", { n: 1 }, \"B\")"}) {
        const File file(greeter(kT, std::string("{") + call + "}"));
        check(file.error().find("TESSERA_SHIM_FORM") == 0, std::string("rejected: ") + call);
    }
}

} // namespace

void test_template_keys_const_keys_context_and_ordinal() {
    std::set<std::string> used;
    const std::set<std::string> catalog{"status.open", "status.closed", "save", "friend_male",
                                        "friend",      "rank_ordinal",  "title"};
    const std::string status =
        "import { useTranslation } from \"react-i18next\";\n"
        "type Status = \"open\" | \"closed\";\n"
        "const SAVE = \"save\";\n"
        "export function Row({ status }: { status: Status }) {\n"
        "  const { t } = useTranslation();\n"
        "  const label = \"title\";\n"
        "  return <Text>{t(`status.${status}`)}{t(SAVE)}{t(label)}"
        "{t(\"friend\", { context: \"male\" })}{t(\"rank\", { ordinal: true, count: 2 })}</Text>;\n"
        "}\n";
    File file(status, &catalog, &used);
    check(file.error().empty(),
          "template, const, context and ordinal keys are accepted: " + file.error());
    check(used == std::set<std::string>{"status.open", "status.closed", "save", "friend_male",
                                        "title", "rank_ordinal"},
          "every expansion is a used catalog id");
    const std::string json = file.json();
    check(contains(json, "status.open") && contains(json, "status.closed"),
          "the template expands to one message per literal");
    const std::set<std::string> no_context{"friend"};
    File fallback(greeter(kT, "{t(\"friend\", { context: \"female\" })}"), &no_context);
    check(fallback.error().empty(), "a missing context falls back to the key: " + fallback.error());
    const File bad_context(greeter(kT, "{t(\"friend\", { context: who })}"));
    check(!bad_context.error().empty(), "a computed context has no form");
    const File bad_ordinal(greeter(kT, "{t(\"rank\", { ordinal: who })}"));
    check(!bad_ordinal.error().empty(), "a computed ordinal has no form");
    const File wide("import { useTranslation } from \"react-i18next\";\n"
                    "export function Row({ kind }: { kind: string }) {\n"
                    "  const { t } = useTranslation();\n"
                    "  return <Text>{t(`kind.${kind}`)}</Text>;\n}\n");
    check(!wide.error().empty(), "a template over a plain string has no form");
}

void test_defaulted_keys_are_collected_for_extraction() {
    std::map<std::string, std::string> defaulted;
    const std::set<std::string> catalog{"known"};
    const std::string source =
        greeter(kT, "{t(\"known\")}{t(\"fresh\", \"Hello {{who}}\", { who })}");
    const std::string text = source;
    jsx::ModuleParseResult parsed = jsx::parse_module(text);
    jsx::SourceMap map(text);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    jsx::FrontEndOptions options;
    options.catalog_keys = &catalog;
    options.defaulted_catalog_keys = &defaulted;
    (void)jsx::expand_custom_hooks(*parsed.root, map, options, sink);
    check(!sink.has_errors(), "the file expands");
    check(defaulted.size() == 1 && defaulted.count("fresh") == 1 &&
              defaulted["fresh"] == "Hello {{who}}",
          "the default of an uncatalogued key is collected as written");
}

int main() {
    test_template_keys_const_keys_context_and_ordinal();
    test_defaulted_keys_are_collected_for_extraction();
    test_a_namespace_prefix_is_a_flat_dotted_id();
    test_use_translation_sets_the_default_namespace();
    test_a_union_typed_key_expands_to_one_message_per_literal();
    test_a_typed_key_through_props_and_an_inline_union();
    test_a_default_value_stands_in_for_a_key_the_catalog_lacks();
    test_unsupported_options_and_bad_option_values();
    return finish("shim_i18n_ns");
}
