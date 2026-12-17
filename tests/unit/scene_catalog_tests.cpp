// SPDX-License-Identifier: MIT
//
// The default-locale catalog in the designer's in-memory path (issues #1105 and #1120;
// docs/specs/store-i18n-shims-v1.md section 4.2). Pins:
//   * a staged catalog makes a `t("key")` preview as its pattern's text, formatted with the same
//     `appfw::ParsedMessage` the runtime uses (plural rules of the default locale included);
//   * without a catalog the preview shows the visible key, as the runtime does for a missing one;
//   * a pattern that does not parse keeps showing its key, and does not blank the preview;
//   * the key check of the CLI applies in the designer's diagnostics: an unknown key is an error,
//     a known one is not, and a catalog that is not JSON is reported as itself;
//   * `ProjectStage` carries the catalog through `input()` and `begin()` forgets it;
//   * the designer lists catalog keys no source of the project reads as warnings on the catalog
//     file, counting files the entry does not reach (#1197), and a project whose keys are all used
//     has the document it had before;
//   * a picked preview locale formats with its own patterns and falls back to the default's text
//     for a key it lacks (#1197).

#include "diagnose.hpp"
#include "scene_dynamic_test_support.hpp"
#include "scene_project.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/testing/err_stream.hpp"
#include "wasm_project_stage.hpp"

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace test = scene_dynamic_test;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_catalog: " << message << "\n";
        ++g_failures;
    }
}

constexpr std::string_view kApp = R"tsx(import { useTranslation } from "react-i18next";

export function App(): Node {
  const { t } = useTranslation();
  return (
    <View>
      <Text>{t("greeting", { name: "Ada" })}</Text>
      <Text>{t("orders.count", { count: 1 })}</Text>
      <Text>{t("orders.count", { count: 3 })}</Text>
      <Text>{t("broken")}</Text>
    </View>
  );
}
)tsx";

constexpr std::string_view kCatalog = R"json({
  "greeting": "Hello, {name}!",
  "orders.count": "{count, plural, one {# order} other {# orders}}",
  "broken": "{unbalanced"
})json";

struct Project {
    std::array<cli::ProjectFile, 1> sources{{{"ui/App.tsx", kApp}}};
    std::array<cli::ProjectFile, 0> sheets{};

    [[nodiscard]] cli::ProjectInput input(std::string_view catalog,
                                          std::string_view locale = "en-US") const {
        return cli::ProjectInput{sources, sheets, "ui/App.tsx", {}, catalog, locale};
    }
};

std::vector<std::string> painted(const cli::ProjectInput& input, std::string& error) {
    cli::PreparedScene scene =
        cli::prepare_scene(input, test::options_for("ui/App.tsx"), "App", nullptr);
    error = scene.error;
    if (!scene.error.empty() || scene.root == nullptr) {
        return {};
    }
    return test::texts(test::snapshot_of(scene, error));
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

void test_a_catalog_shows_the_default_locale_text() {
    const Project project;
    std::string error;
    const auto texts = painted(project.input(kCatalog), error);
    expect(error.empty(), "prepares with a catalog: " + error);
    expect(test::has_text(texts, "Hello, Ada!"), "an argument is formatted: " + test::join(texts));
    expect(test::has_text(texts, "1 order"),
           "the singular plural branch is chosen: " + test::join(texts));
    expect(test::has_text(texts, "3 orders"),
           "the other plural branch is chosen: " + test::join(texts));
}

void test_a_pattern_that_does_not_parse_shows_its_key() {
    const Project project;
    std::string error;
    const auto texts = painted(project.input(kCatalog), error);
    expect(test::has_text(texts, "broken"),
           "an unparseable pattern is the visible key: " + test::join(texts));
}

void test_no_catalog_shows_the_keys() {
    const Project project;
    std::string error;
    const auto texts = painted(project.input({}), error);
    expect(error.empty(), "prepares with no catalog: " + error);
    expect(test::has_text(texts, "greeting"), "the key is shown: " + test::join(texts));
    expect(!test::has_text(texts, "Hello, Ada!"), "no text is invented: " + test::join(texts));
}

void test_the_plural_rules_follow_the_catalog_locale() {
    // Russian has a `few` category an English-rules preview would never choose.
    constexpr std::string_view catalog = R"json({
      "greeting": "x",
      "orders.count": "{count, plural, one {# zakaz} few {# zakaza} other {# zakazov}}",
      "broken": "y"
    })json";
    const Project project;
    std::string error;
    const auto texts = painted(project.input(catalog, "ru"), error);
    expect(error.empty(), "prepares: " + error);
    expect(test::has_text(texts, "3 zakaza"),
           "ru rules pick the few branch for 3: " + test::join(texts));
}

void test_the_key_check_applies_in_the_designer_diagnostics() {
    const Project project;
    // Every key the source reads is in the catalog.
    expect(contains(cli::diagnose_project(project.input(kCatalog)), "\"diagnostics\": []"),
           "a project whose keys are all in the catalog is clean");
    // The catalog lacks `orders.count`, so the read is the compiler's unknown-key error.
    constexpr std::string_view partial = R"json({"greeting": "Hi", "broken": "b"})json";
    const std::string document = cli::diagnose_project(project.input(partial));
    expect(!contains(document, "\"diagnostics\": []"), "an unknown key is reported: " + document);
    expect(contains(document, "orders.count"), "the unknown key is named: " + document);
    // The expansion's own record (#1194): its code and a position, not the walk's generic line.
    expect(contains(document, "\"code\": \"TESSERA_"), "the record has a code: " + document);
    expect(!contains(document, "does not analyse"), "not the generic walk failure: " + document);
    // No catalog: only the literal check applies, as in a build with no catalog input.
    expect(contains(cli::diagnose_project(project.input({})), "\"diagnostics\": []"),
           "no catalog means no key check");
}

void test_a_catalog_that_is_not_json_is_reported() {
    const Project project;
    const std::string document = cli::diagnose_project(project.input("{nope"));
    expect(contains(document, "catalog"), "the catalog is named: " + document);
    expect(!contains(document, "\"diagnostics\": []"), "it is an error: " + document);
}

void test_the_stage_carries_the_theme_asset() {
    cli::ProjectStage stage;
    stage.begin();
    stage.set_theme("{\"themes\":{}}", "dark");
    const cli::ProjectInput staged = stage.input();
    expect(staged.theme_asset == "{\"themes\":{}}" && staged.theme_id == "dark",
           "the stage hands the theme asset over (#1193)");
    stage.begin();
    expect(stage.input().theme_asset.empty() && stage.input().theme_id.empty(),
           "begin() forgets it");
}

void test_the_stage_carries_the_catalog() {
    cli::ProjectStage stage;
    stage.begin();
    stage.set_catalog(kCatalog, "de");
    const cli::ProjectInput staged = stage.input();
    expect(staged.catalog == kCatalog && staged.catalog_locale == "de",
           "the stage hands the catalog over");
    const cli::OwnedProject owned = cli::OwnedProject::of(staged);
    expect(owned.same_as(staged), "an owned copy matches its input");
    // `staged` only views the stage's strings, and set_catalog replaces the catalog string, so it
    // must not be read again: the owned copy taken above is what carries the old program.
    stage.set_catalog("{}", "de");
    expect(!owned.same_as(stage.input()), "a different catalog is a different program");
    stage.begin();
    expect(stage.input().catalog.empty(), "begin forgets the catalog");
}

constexpr std::string_view kOther = R"tsx(import { useTranslation } from "react-i18next";

export function Other(): Node {
  const { t } = useTranslation();
  return <Text>{t("orphan")}</Text>;
}
)tsx";

constexpr std::string_view kCatalogWithOrphan = R"json({
  "greeting": "Hello, {name}!",
  "orders.count": "{count, plural, one {# order} other {# orders}}",
  "broken": "b",
  "orphan": "Orphan"
})json";

void test_unused_keys_are_warnings_on_the_catalog_file() {
    const Project project;
    const auto with_path = [&](std::string_view catalog) {
        cli::ProjectInput input = project.input(catalog);
        input.catalog_path = "locales/en-US.json";
        return input;
    };
    const std::string document = cli::diagnose_project(with_path(kCatalogWithOrphan));
    expect(contains(document, "TESSERA_I18N_UNUSED_KEY") && contains(document, "orphan"),
           "an unread key is reported: " + document);
    expect(contains(document, "\"severity\": \"warning\""), "as a warning: " + document);
    expect(contains(document, "locales/en-US.json"), "on the catalog file: " + document);
    expect(!contains(document, "greeting`"), "a key that is read is not reported: " + document);
    expect(contains(cli::diagnose_project(with_path(kCatalog)), "\"diagnostics\": []"),
           "all keys used: the document is as before");
    expect(
        contains(cli::diagnose_project(project.input(kCatalogWithOrphan)), "\"diagnostics\": []"),
        "no catalog path: no report");
}

void test_a_read_in_a_file_the_entry_does_not_reach_counts() {
    const std::array<cli::ProjectFile, 2> sources{{{"ui/App.tsx", kApp}, {"ui/Other.tsx", kOther}}};
    const std::array<cli::ProjectFile, 0> sheets{};
    cli::ProjectInput input{sources, sheets, "ui/App.tsx", {}, kCatalogWithOrphan, "en-US"};
    input.catalog_path = "locales/en-US.json";
    expect(contains(cli::diagnose_project(input), "\"diagnostics\": []"),
           "a key read by an unreached source is used");
    const std::array<cli::ProjectFile, 2> broken{
        {{"ui/App.tsx", kApp}, {"ui/Other.tsx", "export function ("}}};
    input.sources = broken;
    expect(contains(cli::diagnose_project(input), "\"diagnostics\": []"),
           "a source that does not parse suppresses the report");
}

// A source that reads an imported enum does not parse alone (#1034); the report parses it the way
// the walk does, so it stays on for such a project (#1202).
void test_an_imported_namespace_does_not_switch_the_report_off() {
    constexpr std::string_view shared = "export enum Tone { Warm = \"warm\" }\n";
    constexpr std::string_view reader = R"tsx(import { useTranslation } from "react-i18next";
import { Tone } from "./Shared";

type Warm = typeof Tone[keyof typeof Tone];

export function Reader(): Node {
  const { t } = useTranslation();
  return <View><Text>{t("greeting", { name: "Ada" })}</Text></View>;
}
)tsx";
    expect(!tessera::compiler::jsx::parse_module(reader).ok(),
           "the reader does not parse without the seeded namespace");
    const std::array<cli::ProjectFile, 3> sources{
        {{"ui/App.tsx", kApp}, {"ui/Reader.tsx", reader}, {"ui/Shared.tsx", shared}}};
    const std::array<cli::ProjectFile, 0> sheets{};
    cli::ProjectInput input{sources, sheets, "ui/App.tsx", {}, kCatalogWithOrphan, "en-US"};
    input.catalog_path = "locales/en-US.json";
    const std::string document = cli::diagnose_project(input);
    expect(contains(document, "TESSERA_I18N_UNUSED_KEY") && contains(document, "orphan"),
           "the unused key is still reported: " + document);
}

void test_a_picked_locale_formats_with_its_own_patterns() {
    constexpr std::string_view german = R"json({
      "greeting": "Hallo, {name}!",
      "orders.count": "{count, plural, one {# Bestellung} other {# Bestellungen}}"
    })json";
    const Project project;
    cli::ProjectInput input = project.input(kCatalog, "en-US");
    input.preview_catalog = german;
    input.preview_locale = "de";
    std::string error;
    const auto texts = painted(input, error);
    expect(error.empty(), "prepares with a preview locale: " + error);
    expect(test::has_text(texts, "Hallo, Ada!"), "the picked text is shown: " + test::join(texts));
    expect(test::has_text(texts, "3 Bestellungen"), "its plural is used: " + test::join(texts));
    expect(test::has_text(texts, "broken"),
           "a key the locale lacks falls back to the default (here an unparseable one): " +
               test::join(texts));
    // The key check still reads the default catalog, so a partial translation is not an error.
    expect(contains(cli::diagnose_project(input), "\"diagnostics\": []"),
           "a partial translation is not an unknown key");
    input.preview_catalog = "{nope";
    painted(input, error);
    expect(contains(error, "catalog (de)"), "a malformed picked catalog is named: " + error);
}

void test_the_stage_carries_the_unused_key_and_preview_inputs() {
    cli::ProjectStage stage;
    stage.begin();
    stage.set_catalog_path("locales/en-US.json");
    stage.set_preview_catalog("{}", "de");
    const cli::ProjectInput staged = stage.input();
    expect(staged.catalog_path == "locales/en-US.json" && staged.preview_catalog == "{}" &&
               staged.preview_locale == "de",
           "the stage hands them over");
    expect(!cli::OwnedProject::of(staged).same_as(cli::ProjectInput{}),
           "a preview locale is part of the program identity");
    stage.begin();
    expect(stage.input().catalog_path.empty() && stage.input().preview_catalog.empty(),
           "begin forgets them");
}

} // namespace

int main() {
    test_unused_keys_are_warnings_on_the_catalog_file();
    test_a_read_in_a_file_the_entry_does_not_reach_counts();
    test_an_imported_namespace_does_not_switch_the_report_off();
    test_a_picked_locale_formats_with_its_own_patterns();
    test_the_stage_carries_the_unused_key_and_preview_inputs();
    test_a_catalog_shows_the_default_locale_text();
    test_a_pattern_that_does_not_parse_shows_its_key();
    test_no_catalog_shows_the_keys();
    test_the_plural_rules_follow_the_catalog_locale();
    test_the_key_check_applies_in_the_designer_diagnostics();
    test_a_catalog_that_is_not_json_is_reported();
    test_the_stage_carries_the_catalog();
    test_the_stage_carries_the_theme_asset();
    return g_failures == 0 ? 0 : 1;
}
