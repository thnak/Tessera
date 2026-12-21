// SPDX-License-Identifier: MIT
//
// A whole project through the preview's evaluator (`evaluate_project`).
//
// The studio used to compile one file and a page-owned stylesheet textarea. A real project is an
// entry component that imports other components and stylesheets, so these cases pin the rules that
// make the preview answer what a native build would:
//
//   * the program is what the ENTRY reaches: an unrelated file is neither parsed nor compiled, so a
//     half-typed file cannot blank the screen;
//   * the selected component is the entry's, not an imported building block;
//   * the stylesheets are the IMPORTED ones, in the web's import-graph order, and a sheet that sits
//     in the project but is never imported contributes nothing;
//   * a project with no entry, or a bad entry, or a broken import says so and names the file --
//     there is no default file to fall back to.

#include "diagnose.hpp"
#include "scene_evaluate.hpp"
#include "tessera/testing/err_stream.hpp"
#include "wasm_project_stage.hpp"

#include <array>
#include <string>
#include <string_view>

namespace {

namespace cli = tessera::compiler::codegen::cli;

int failures = 0;

void expect(bool condition, std::string_view what) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << what << '\n';
        ++failures;
    }
}

constexpr std::string_view kApp = R"tsx(import "../styles/theme.css";
import { Home } from "./Home";

export function App(): Node {
  return (
    <View>
      <Home />
    </View>
  );
}
)tsx";

constexpr std::string_view kHome = R"tsx(import "./home.css";

export function Home(): Node {
  return (
    <View>
      <Text>Home</Text>
    </View>
  );
}
)tsx";

constexpr std::string_view kUnrelated = "export function Broken(): Node { return (";

constexpr std::string_view kTheme = "View { background: #fff; }\n";
constexpr std::string_view kHomeCss = "Text { color: #123456; }\n";
constexpr std::string_view kOrphan = "Button { color: red; }\n";

struct Project {
    std::array<cli::ProjectFile, 3> sources{{
        {"ui/App.tsx", kApp},
        {"ui/Home.tsx", kHome},
        {"ui/Unrelated.tsx", kUnrelated},
    }};
    std::array<cli::ProjectFile, 3> sheets{{
        {"styles/theme.css", kTheme},
        {"ui/home.css", kHomeCss},
        {"styles/orphan.css", kOrphan},
    }};

    [[nodiscard]] cli::ProjectInput input(std::string_view entry) const {
        return cli::ProjectInput{sources, sheets, entry};
    }
};

void test_the_entry_component_is_selected() {
    const Project project;
    const auto scene = cli::evaluate_project(project.input("ui/App.tsx"), "demo", {});
    expect(scene.has_value(), "the project evaluates");
    if (!scene) {
        return;
    }
    expect(scene->selected().name == "App", "the entry's component is selected, not Home");
}

void test_an_unreached_file_is_not_compiled() {
    // `ui/Unrelated.tsx` does not parse. The entry never imports it, so it must not matter.
    const Project project;
    const auto scene = cli::evaluate_project(project.input("ui/App.tsx"), "demo", {});
    expect(scene.has_value(), "an unparseable file the entry never reaches does not fail the run");
}

void test_sheets_are_the_imported_ones_in_import_order() {
    const Project project;
    const auto scene = cli::evaluate_project(project.input("ui/App.tsx"), "demo", {});
    if (!scene) {
        expect(false, "the project evaluates");
        return;
    }
    // App imports theme.css first, then Home, which imports home.css: depth-first, first import
    // wins.
    expect(scene->sheets.size() == 2, "exactly the imported sheets");
    if (scene->sheets.size() != 2) {
        return;
    }
    expect(scene->sheets[0].path == "styles/theme.css", "the entry's own import is first");
    expect(scene->sheets[1].path == "ui/home.css",
           "an imported file's sheet follows, relative to it");
    expect(scene->sheets[1].text == kHomeCss, "the sheet carries the project's bytes");
    for (const cli::SheetUse& sheet : scene->sheets) {
        expect(sheet.path != "styles/orphan.css", "a sheet nothing imports contributes nothing");
    }
}

void test_a_selected_component_must_be_in_the_entry() {
    const Project project;
    const auto scene = cli::evaluate_project(project.input("ui/App.tsx"), "demo", "Home");
    expect(!scene.has_value() && scene.error().code == cli::EvaluateErrorCode::NoComponent,
           "Home is imported, not declared by the entry, so it is not selectable from it");
}

void test_no_entry_is_an_error_and_not_a_default() {
    const Project project;
    const auto none = cli::evaluate_project(project.input(""), "demo", {});
    expect(!none.has_value() && none.error().code == cli::EvaluateErrorCode::NoEntry,
           "an empty entry is refused");
    const auto missing = cli::evaluate_project(project.input("ui/Gone.tsx"), "demo", {});
    expect(!missing.has_value() && missing.error().code == cli::EvaluateErrorCode::NoEntry,
           "an entry that is not a project file is refused");
    expect(!missing.has_value() && missing.error().detail.find("ui/Gone.tsx") != std::string::npos,
           "the refusal names the entry");
}

void test_a_broken_reached_file_names_itself() {
    const Project project;
    const auto scene = cli::evaluate_project(project.input("ui/Unrelated.tsx"), "demo", {});
    expect(!scene.has_value() && scene.error().code == cli::EvaluateErrorCode::File &&
               scene.error().file == "ui/Unrelated.tsx",
           "a file that does not parse is named when the entry is that file");
}

void test_a_missing_import_names_the_importer() {
    constexpr std::string_view kLost = R"tsx(import { Nope } from "./Nope";

export function Lost(): Node {
  return (<View />);
}
)tsx";
    const std::array<cli::ProjectFile, 1> sources{{{"ui/Lost.tsx", kLost}}};
    const cli::ProjectInput input{sources, {}, "ui/Lost.tsx"};
    const auto scene = cli::evaluate_project(input, "demo", {});
    expect(!scene.has_value() && scene.error().code == cli::EvaluateErrorCode::File &&
               scene.error().file == "ui/Lost.tsx" &&
               scene.error().detail.find("./Nope") != std::string::npos,
           "an import that names no file is reported against the importing file");
}

void test_a_missing_stylesheet_names_the_importer() {
    const std::array<cli::ProjectFile, 2> sources{{{"ui/App.tsx", kApp}, {"ui/Home.tsx", kHome}}};
    const std::array<cli::ProjectFile, 1> sheets{
        {{"styles/theme.css", kTheme}}}; // home.css missing
    const cli::ProjectInput input{sources, sheets, "ui/App.tsx"};
    const auto scene = cli::evaluate_project(input, "demo", {});
    expect(!scene.has_value() && scene.error().file == "ui/Home.tsx",
           "a stylesheet that is not in the project fails the file that imports it");
}

// A bare specifier through a configured package root: the walk reaches the package file and the
// lowering binds it, exactly as the codegen driver does with `packages` of tessera.json. Without
// the root the same import is the lowering's unsupported-specifier error, reported (not blanked).
void test_a_package_import_resolves_through_its_root() {
    constexpr std::string_view kUsesKit = R"tsx(import { Widget } from "mykit/Widget";

export function App(): Node {
  return (<View><Widget /></View>);
}
)tsx";
    constexpr std::string_view kWidget = R"tsx(export function Widget(): Node {
  return (<View><Text>Widget</Text></View>);
}
)tsx";
    const std::array<cli::ProjectFile, 2> sources{
        {{"ui/App.tsx", kUsesKit}, {"packages/mykit/Widget.tsx", kWidget}}};
    const std::array<cli::ProjectPackage, 1> packages{{{"mykit", "packages/mykit"}}};
    cli::ProjectInput input{sources, {}, "ui/App.tsx"};
    input.packages = packages;

    const auto scene = cli::evaluate_project(input, "demo", {});
    expect(scene.has_value(), "a package import evaluates through its configured root");
    expect(cli::diagnose_project(input).find("\"diagnostics\": []") != std::string::npos,
           "a package import diagnoses clean");

    const cli::ProjectInput bare{sources, {}, "ui/App.tsx"};
    const auto refused = cli::evaluate_project(bare, "demo", {});
    expect(!refused.has_value(), "without the package root the bare specifier does not resolve");
}

// The shipped samples configure `tessera-ui` at `packages/tessera-ui` without carrying the folder
// (the library ships with the compiler as the bundled registry generated from it, #1800). A root
// with no staged sources must fall through to that registry -- walk and lowering agreeing --
// instead of failing `tessera-ui/Form` as a missing project file. A registry component (Form)
// resolves; a component the registry does not carry (NotInTheLibrary) is refused by the registry's
// own words, and a project that *does* stage its own library sources under the root compiles them
// as files.
void test_configured_library_root_without_sources_uses_the_registry() {
    constexpr std::string_view kUsesForm = R"tsx(import { Form } from "tessera-ui/Form";

export function App(): Node {
  return (<View><Form /></View>);
}
)tsx";
    const std::array<cli::ProjectFile, 1> sources{{{"ui/App.tsx", kUsesForm}}};
    const std::array<cli::ProjectPackage, 1> packages{{{"tessera-ui", "packages/tessera-ui"}}};
    cli::ProjectInput input{sources, {}, "ui/App.tsx"};
    input.packages = packages;

    const auto scene = cli::evaluate_project(input, "demo", {});
    expect(scene.has_value(),
           "a configured-but-absent library root still resolves the bundled registry: " +
               (scene ? std::string() : scene.error().detail));
    expect(cli::diagnose_project(input).find("\"diagnostics\": []") != std::string::npos,
           "the registry import diagnoses clean");

    constexpr std::string_view kUsesButton =
        R"tsx(import { NotInTheLibrary } from "tessera-ui/NotInTheLibrary";

export function App(): Node {
  return (<View><NotInTheLibrary /></View>);
}
)tsx";
    const std::array<cli::ProjectFile, 1> button_sources{{{"ui/App.tsx", kUsesButton}}};
    cli::ProjectInput button_input{button_sources, {}, "ui/App.tsx"};
    button_input.packages = packages;
    const auto refused = cli::evaluate_project(button_input, "demo", {});
    expect(!refused.has_value(),
           "a component outside the bundled registry is refused, not chased as a missing file");
    expect(cli::diagnose_project(button_input).find("tessera-ui") != std::string::npos,
           "the refusal names the library import");
}

void test_a_windows_path_is_the_same_file() {
    const std::array<cli::ProjectFile, 2> sources{{{"ui\\App.tsx", kApp}, {"ui\\Home.tsx", kHome}}};
    const std::array<cli::ProjectFile, 2> sheets{
        {{"styles\\theme.css", kTheme}, {"ui\\home.css", kHomeCss}}};
    const cli::ProjectInput input{sources, sheets, "ui/App.tsx"};
    const auto scene = cli::evaluate_project(input, "demo", {});
    expect(scene.has_value(),
           "backslash paths normalize to the POSIX form every id is hashed from");
}

// ---- the diagnostics document of a project ---------------------------------------------------

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

void test_a_clean_project_has_no_diagnostics() {
    const Project project;
    const std::string document = cli::diagnose_project(project.input("ui/App.tsx"));
    expect(contains(document, "\"diagnostics\": []"),
           "a clean project reports nothing: " + document);
    expect(contains(document, "ui/App.tsx"), "the entry is the document's primary file");
}

void test_a_parse_error_is_attributed_to_the_file_it_is_in() {
    constexpr std::string_view kBrokenHome = "export function Home(): Node { return (";
    const std::array<cli::ProjectFile, 2> sources{
        {{"ui/App.tsx", kApp}, {"ui/Home.tsx", kBrokenHome}}};
    const std::array<cli::ProjectFile, 2> sheets{
        {{"styles/theme.css", kTheme}, {"ui/home.css", kHomeCss}}};
    const std::string document =
        cli::diagnose_project(cli::ProjectInput{sources, sheets, "ui/App.tsx"});
    expect(contains(document, "\"file\": \"ui/Home.tsx\""),
           "a syntax error in an imported file names that file, not the entry: " + document);
}

void test_a_lowering_error_is_attributed_to_the_file_it_is_in() {
    // Parses and analyses, but `<Mystery />` names no component, so the lowering rejects it.
    constexpr std::string_view kBadHome = R"tsx(export function Home(): Node {
  return (<View><Mystery /></View>);
}
)tsx";
    const std::array<cli::ProjectFile, 2> sources{
        {{"ui/App.tsx", kApp}, {"ui/Home.tsx", kBadHome}}};
    const std::array<cli::ProjectFile, 2> sheets{
        {{"styles/theme.css", kTheme}, {"ui/home.css", kHomeCss}}};
    const std::string document =
        cli::diagnose_project(cli::ProjectInput{sources, sheets, "ui/App.tsx"});
    expect(!contains(document, "\"diagnostics\": []"),
           "the bad component is reported: " + document);
    expect(contains(document, "\"file\": \"ui/Home.tsx\""),
           "a lowering error is attributed to the imported file it is in: " + document);
}

void test_diagnosing_without_an_entry_says_so() {
    const Project project;
    expect(contains(cli::diagnose_project(project.input("")), "names no entry"),
           "no entry is reported");
    expect(contains(cli::diagnose_project(project.input("ui/Gone.tsx")), "ui/Gone.tsx"),
           "an entry that is not a file is named");
}

// The Studio's stage mirrors the host loader's package table: `add_package` reaches
// `ProjectInput::packages` (re-staging a name replaces its root) and `begin` forgets it, so a
// package import evaluates over the staged project exactly as over the folder.
void test_the_stage_carries_the_package_table() {
    cli::ProjectStage stage;
    stage.begin();
    stage.add_source("ui/App.tsx", "import { Widget } from \"mykit/Widget\";\n"
                                   "export function App(): Node {\n"
                                   "  return (<View><Widget /></View>);\n"
                                   "}\n");
    stage.add_source("packages/mykit/Widget.tsx", "export function Widget(): Node {\n"
                                                  "  return (<View><Text>Widget</Text></View>);\n"
                                                  "}\n");
    stage.set_entry("ui/App.tsx");
    stage.add_package("mykit", "packages/mykit");
    stage.add_package("mykit", "packages/mykit");

    const cli::ProjectInput input = stage.input();
    expect(input.packages.size() == 1 && input.packages[0].name == "mykit" &&
               input.packages[0].root == "packages/mykit",
           "the stage stages one package root per name");
    const auto scene = cli::evaluate_project(input, "demo", {});
    expect(scene.has_value(), "a package import evaluates over the staged project");

    stage.begin();
    expect(stage.input().packages.empty(), "begin forgets the package table");
}

} // namespace

int main() {
    test_a_clean_project_has_no_diagnostics();
    test_a_parse_error_is_attributed_to_the_file_it_is_in();
    test_a_lowering_error_is_attributed_to_the_file_it_is_in();
    test_diagnosing_without_an_entry_says_so();
    test_the_entry_component_is_selected();
    test_an_unreached_file_is_not_compiled();
    test_sheets_are_the_imported_ones_in_import_order();
    test_a_selected_component_must_be_in_the_entry();
    test_no_entry_is_an_error_and_not_a_default();
    test_a_broken_reached_file_names_itself();
    test_a_missing_import_names_the_importer();
    test_a_missing_stylesheet_names_the_importer();
    test_a_package_import_resolves_through_its_root();
    test_configured_library_root_without_sources_uses_the_registry();
    test_the_stage_carries_the_package_table();
    test_a_windows_path_is_the_same_file();
    if (failures != 0) {
        tessera::testing::err() << "scene_project: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "scene_project: ok\n";
    return 0;
}
