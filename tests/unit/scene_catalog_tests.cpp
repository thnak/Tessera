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
//   * `ProjectStage` carries the catalog through `input()` and `begin()` forgets it.

#include "diagnose.hpp"
#include "scene_dynamic_test_support.hpp"
#include "scene_project.hpp"
#include "wasm_project_stage.hpp"

#include <array>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace test = scene_dynamic_test;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "scene_catalog: " << message << "\n";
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
    expect(cli::OwnedProject::of(staged).same_as(staged), "an owned copy matches its input");
    stage.set_catalog("{}", "de");
    expect(!cli::OwnedProject::of(staged).same_as(stage.input()),
           "a different catalog is a different program");
    stage.begin();
    expect(stage.input().catalog.empty(), "begin forgets the catalog");
}

} // namespace

int main() {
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
