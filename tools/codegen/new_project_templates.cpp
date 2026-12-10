// SPDX-License-Identifier: MIT

// The project and build file bodies `tessera new` writes (issue #77,
// docs/guides/project-generator.md): tessera.json, CMakeLists.txt, CMakePresets.json,
// .clang-format, .gitignore, ui/elements.json and README.md. The app sources the user edits
// (ui/App.tsx, the developer class, src/main.cpp) are in new_project_app_source.cpp.
//
// Every byte here is a function of the template name and `Options` alone, so two runs with the same
// arguments produce identical trees. Nothing is read from the environment, the clock or the
// filesystem, no path is made absolute, and no separator is host-dependent: the templates are
// POSIX-style project-relative paths and LF text on every platform.
//
// The layout follows docs/guides/project-generator.md "Generated project layout" where that tree
// names a file. Where the doc's shape is aspirational it follows an existing sample instead; the
// reasoning is in new_project_app_source.cpp, which owns those files.
//
// No font and no theme asset is scaffolded. Both are licensed third-party assets; the README says
// where they go and `tessera new` never copies or downloads one.

#include "app_identity.hpp"
#include "app_identity_emit.hpp"
#include "new_project_internal.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::generator {
namespace {

using internal::app_css;
using internal::app_header;
using internal::app_source;
using internal::app_tsx;
using internal::main_source;

File file(std::string path, std::string text) {
    return File{std::move(path), std::move(text)};
}

// The project config. Fields and defaults are docs/specs/project-config-v1.md; `hooks.allowed` is
// the template's real hook set, so the compiler rejects a hook the template never opted into.
std::string tessera_json(const Options& options, std::vector<std::string> hooks, bool library) {
    std::string allowed;
    for (const std::string& hook : hooks) {
        allowed += allowed.empty() ? "" : ", ";
        allowed += "\"" + hook + "\"";
    }
    std::string text;
    text += "{\n";
    text += "  \"$schema\": \"https://tessera.dev/schema/project-v1.json\",\n";
    text += "  \"schemaVersion\": 2,\n";
    text += "  \"app\": {\n";
    // The app identity (docs/specs/app-identity-v1.md): a display name and an icon of the user's
    // own to replace, and a placeholder id that is a valid reverse-DNS name to change before
    // shipping. `window.title` is absent on purpose: it defaults to the display name.
    text += "    \"name\": \"" + options.app_name + "\",\n";
    text += "    \"displayName\": \"" + identity::json_escape(options.display_name) + "\",\n";
    text += "    \"version\": \"0.1.0\",\n";
    text += "    \"id\": \"" + identity::default_app_id(options.ns) + "\",\n";
    text += "    \"categories\": [\"Utility\"],\n";
    text += "    \"icon\": \"assets/icon.svg\",\n";
    text += "    \"entry\": \"ui/App.tsx\",\n";
    text += "    \"namespace\": \"" + options.ns + "\",\n";
    text += "    \"targets\": [\"windows\", \"linux\"],\n";
    text += "    \"renderer\": \"vulkan\"\n";
    text += "  },\n";
    text += "  \"window\": {\n";
    text += "    \"width\": 900,\n";
    text += "    \"height\": 620\n";
    text += "  },\n";
    if (library) {
        // A package root is project-relative by contract (project-config-v1.md); CMake stages the
        // library there from the Tessera checkout.
        text += "  \"packages\": [\n";
        text += "    {\n";
        text += "      \"name\": \"tessera-ui\",\n";
        text += "      \"root\": \"packages/tessera-ui\"\n";
        text += "    }\n";
        text += "  ],\n";
    }
    text += "  \"ui\": {\n";
    text += "    \"sourceDirs\": [\"ui\"],\n";
    text += "    \"include\": [\"**/*.tsx\"],\n";
    text += "    \"hooks\": {\n";
    text += "      \"allowed\": [" + allowed + "],\n";
    text += "      \"strict\": true\n";
    text += "    },\n";
    text += "    \"bindings\": {\n";
    text += "      \"annotation\": \"// Note: bind::\",\n";
    text += "      \"manifest\": \"generated/bindings.json\"\n";
    text += "    }\n";
    text += "  },\n";
    text += "  \"codegen\": {\n";
    text += "    \"outDir\": \"generated\",\n";
    text += "    \"namespace\": \"" + options.ns + "::gen\",\n";
    text += "    \"deterministic\": true\n";
    text += "  },\n";
    text += "  \"build\": {\n";
    text += "    \"preset\": \"dev\",\n";
    text += "    \"staticRuntime\": true\n";
    text += "  },\n";
    text += "  \"runtime\": {\n";
    text += "    \"fixedTimestepHz\": 60,\n";
    text += "    \"renderOnDemand\": true\n";
    text += "  },\n";
    text += "  \"diagnostics\": {\n";
    text += "    \"level\": \"info\",\n";
    text += "    \"telemetry\": false\n";
    text += "  }\n";
    text += "}\n";
    return text;
}

// Two routes to the framework, in the order a new user needs them. Nothing is fetched: route A is
// an installed SDK (issue #77 task 2, not shipped yet), route B is the checkout the user already
// has. A configure failure names both instead of dumping a find_package error.
std::string cmake_lists(const Options& options, bool library) {
    std::string text;
    text += "# SPDX-License-Identifier: MIT\n";
    text += "#\n";
    text += "# " + options.app_name + " -- generated by `tessera new` (issue #77).\n";
    text += "#\n";
    text += "# This project needs the Tessera framework. `tessera new` downloads nothing, so pick "
            "one of:\n";
    text += "#\n";
    text += "#   A. an installed Tessera SDK that provides TesseraConfig.cmake:\n";
    text += "#        cmake --preset dev -DCMAKE_PREFIX_PATH=<sdk>\n";
    text += "#   B. a Tessera checkout (builds the framework as part of this project):\n";
    text += "#        cmake --preset dev -DTESSERA_SOURCE_DIR=<checkout>\n";
    text += "#\n";
    text += "# Route B is the one that works today; a release archive for route A is tracked by "
            "issue\n";
    text += "# #77 and does not exist yet.\n";
    text += "\n";
    text += "cmake_minimum_required(VERSION 3.24)\n";
    text += "project(" + options.app_name + " LANGUAGES C CXX)\n";
    text += "\n";
    text += "set(CMAKE_CXX_STANDARD 23)\n";
    text += "set(CMAKE_CXX_STANDARD_REQUIRED ON)\n";
    text += "set(CMAKE_CXX_EXTENSIONS OFF)\n";
    text += "set(CMAKE_EXPORT_COMPILE_COMMANDS ON)\n";
    text += "\n";
    text += "# Static linking is a hard requirement (ADR-012; tessera.json build.staticRuntime "
            "must be\n";
    text +=
        "# true). The app and the framework must agree on the C/C++ runtime, and this setting is\n";
    text += "# inherited by add_subdirectory below, so set it before the framework is added.\n";
    text += "if (MSVC)\n";
    text += "    set(CMAKE_MSVC_RUNTIME_LIBRARY \"MultiThreaded$<$<CONFIG:Debug>:Debug>\")\n";
    text += "endif ()\n";
    text += "\n";
    text += "set(TESSERA_SOURCE_DIR \"\" CACHE PATH\n";
    text +=
        "    \"Tessera checkout to build this project against (route B). Empty: find_package\")\n";
    text += "\n";
    text += "if (TESSERA_SOURCE_DIR)\n";
    text += "    # A framework checkout brings its own tests and PoCs; a new app wants neither.\n";
    text += "    set(TESSERA_BUILD_TESTS OFF CACHE BOOL \"\" FORCE)\n";
    text += "    set(TESSERA_BUILD_POC OFF CACHE BOOL \"\" FORCE)\n";
    text += "    add_subdirectory(${TESSERA_SOURCE_DIR} ${CMAKE_BINARY_DIR}/tessera)\n";
    text += "else ()\n";
    text += "    find_package(Tessera CONFIG REQUIRED)\n";
    text += "endif ()\n";
    text += "\n";
    if (library) {
        // The package root of tessera.json is project-relative, so the library is copied in rather
        // than referenced across directories. packages/ is gitignored build input, like generated/.
        text += "# The bundled component library (the `packages` entry of tessera.json resolves to "
                "packages/tessera-ui).\n";
        text += "# A package root is project-relative, so it is staged here from the framework; "
                "packages/ is\n";
        text += "# gitignored. Route A (an SDK) passes -DTESSERA_PACKAGES_DIR=<sdk>/packages.\n";
        text +=
            "set(TESSERA_PACKAGES_DIR \"\" CACHE PATH \"Directory holding the tessera-ui package "
            "(route A)\")\n";
        text += "if (TESSERA_SOURCE_DIR)\n";
        text += "    set(TESSERA_PACKAGES_DIR \"${TESSERA_SOURCE_DIR}/packages\")\n";
        text += "endif ()\n";
        text += "if (NOT EXISTS \"${TESSERA_PACKAGES_DIR}/tessera-ui\")\n";
        text += "    message(FATAL_ERROR \"tessera-ui not found: pass "
                "-DTESSERA_SOURCE_DIR=<checkout> or "
                "-DTESSERA_PACKAGES_DIR=<dir>\")\n";
        text += "endif ()\n";
        text += "file(COPY \"${TESSERA_PACKAGES_DIR}/tessera-ui\" DESTINATION "
                "\"${CMAKE_CURRENT_SOURCE_DIR}/packages\")\n";
        text += "\n";
    }
    text += "# The generated base lives in the build output directory, never in the source tree\n";
    text +=
        "# (docs/guides/developer-workflow.md: generated code is build output, not committed).\n";
    text += "set(GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)\n";
    text += "set(APP_TSX ${CMAKE_CURRENT_SOURCE_DIR}/ui/App.tsx)\n";
    text += "file(MAKE_DIRECTORY ${GENERATED_DIR})\n";
    text += "\n";
    text += "# Add-ons (ADR-082): a package of tessera.json whose tessera-package.json carries "
            "native\n";
    text += "# sources, shaders or assets is built in by cmake/TesseraAddOns.cmake. Without a "
            "checkout\n";
    text += "# (route A) the module is absent and no add-on resource is wired.\n";
    text += "include(\"${TESSERA_SOURCE_DIR}/cmake/TesseraAddOns.cmake\" OPTIONAL)\n";
    text += "set(ADD_ON_OUTPUTS \"\")\n";
    text += "set(ADD_ON_INPUTS \"\")\n";
    text += "if (COMMAND tessera_add_on_files)\n";
    text += "    tessera_add_on_files(ADD_ON_OUTPUTS ADD_ON_INPUTS NAMESPACE " + options.ns +
            " GENERATED_DIR ${GENERATED_DIR})\n";
    text += "endif ()\n";
    text += "\n";
    std::string outputs = "${GENERATED_DIR}/App.g.hpp";
    std::string sources;
    if (library) {
        // Every imported library component gets a generated base and a scaffolded developer class.
        for (const std::string& name : internal::settings_components()) {
            outputs += "\n           ${GENERATED_DIR}/" + name + ".g.hpp ${GENERATED_DIR}/" + name +
                       ".hpp ${GENERATED_DIR}/" + name + ".cpp";
            sources += "\n    ${GENERATED_DIR}/" + name + ".cpp";
        }
    }
    text += "add_custom_command(\n";
    text += "    OUTPUT " + outputs + " ${ADD_ON_OUTPUTS}\n";
    text += "    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write --out ${GENERATED_DIR}\n";
    text += "            --namespace " + options.ns +
            " --root ${CMAKE_CURRENT_SOURCE_DIR} ${APP_TSX}\n";
    text += library
                ? "    DEPENDS tessera_codegen_cli ${APP_TSX} ${TESSERA_PACKAGES_DIR}/tessera-ui "
                  "${ADD_ON_INPUTS}\n"
                : "    DEPENDS tessera_codegen_cli ${APP_TSX} ${ADD_ON_INPUTS}\n";
    text += "    COMMENT \"Generating App.g.hpp from ui/App.tsx\"\n";
    text += "    VERBATIM)\n";
    text += "\n";
    text +=
        "# App identity (ADR-127, docs/specs/app-identity-v1.md): tessera_identity checks the app "
        "table of\n";
    text += "# tessera.json, renders assets/icon.svg to every icon size and writes the platform "
            "files: the\n";
    text += "# window title header, the Windows resource script (icon, version resource, manifest) "
            "and the\n";
    text += "# Linux .desktop entry and icon theme files. Android, macOS and the web files are "
            "generated by\n";
    text += "# running it with --platform android|macos|web (docs/guides/app-identity.md).\n";
    text += "set(IDENTITY_DIR ${CMAKE_CURRENT_BINARY_DIR}/identity)\n";
    text += "set(IDENTITY_PLATFORMS --platform cpp)\n";
    text += "set(IDENTITY_OUTPUTS ${IDENTITY_DIR}/cpp/app_identity.g.hpp)\n";
    text += "if (WIN32)\n";
    text += "    enable_language(RC)\n";
    text += "    list(APPEND IDENTITY_PLATFORMS --platform windows)\n";
    text += "    list(APPEND IDENTITY_OUTPUTS ${IDENTITY_DIR}/windows/app.rc)\n";
    text += "elseif (UNIX AND NOT APPLE)\n";
    text += "    list(APPEND IDENTITY_PLATFORMS --platform linux)\n";
    text += "endif ()\n";
    text += "file(GLOB IDENTITY_ASSETS CONFIGURE_DEPENDS\n";
    text +=
        "    ${CMAKE_CURRENT_SOURCE_DIR}/assets/*.svg ${CMAKE_CURRENT_SOURCE_DIR}/assets/*.png)\n";
    text += "add_custom_command(\n";
    text += "    OUTPUT ${IDENTITY_OUTPUTS}\n";
    text += "    COMMAND $<TARGET_FILE:tessera_identity_cli> emit --project "
            "${CMAKE_CURRENT_SOURCE_DIR}\n";
    text += "            --out ${IDENTITY_DIR} ${IDENTITY_PLATFORMS}\n";
    text += "    DEPENDS tessera_identity_cli ${CMAKE_CURRENT_SOURCE_DIR}/tessera.json "
            "${IDENTITY_ASSETS}\n";
    text += "    COMMENT \"Generating the app identity from tessera.json\"\n";
    text += "    VERBATIM)\n";
    text += "\n";
    text += "add_executable(" + options.app_name + "\n";
    text += "    src/main.cpp\n";
    text += "    src/App.cpp\n";
    text += "    ${GENERATED_DIR}/App.g.hpp" + sources + "\n";
    text += "    ${IDENTITY_OUTPUTS})\n";
    text += "\n";
    text +=
        "# src/ first: `#include \"App.hpp\"` must resolve to the developer class, never to the\n";
    text +=
        "# identical-name stub the generator scaffolds into GENERATED_DIR for a new component.\n";
    text += "target_include_directories(" + options.app_name + " PRIVATE\n";
    text += "    ${CMAKE_CURRENT_SOURCE_DIR}/src\n";
    text += "    ${GENERATED_DIR}\n";
    text += "    ${IDENTITY_DIR}/cpp)\n";
    text += "target_compile_features(" + options.app_name + " PRIVATE cxx_std_23)\n";
    text += "if (COMMAND tessera_apply_add_ons)\n";
    text += "    tessera_apply_add_ons(" + options.app_name + ")\n";
    text += "endif ()\n";
    text += "\n";
    text += "if (TARGET tessera_app_window)\n";
    text += "    target_link_libraries(" + options.app_name +
            " PRIVATE tessera_app_window tessera_harness_image)\n";
    text += "else ()\n";
    text += "    target_link_libraries(" + options.app_name +
            " PRIVATE Tessera::app_window Tessera::harness_image)\n";
    text += "endif ()\n";
    text += "\n";
    text += "if (MSVC)\n";
    text +=
        "    target_compile_options(" + options.app_name + " PRIVATE /W4 /permissive- /utf-8)\n";
    text += "    # The generated resource script embeds the application manifest; the linker's own "
            "would be a\n";
    text += "    # duplicate resource.\n";
    text += "    target_link_options(" + options.app_name + " PRIVATE /MANIFEST:NO)\n";
    text += "else ()\n";
    text +=
        "    target_compile_options(" + options.app_name + " PRIVATE -Wall -Wextra -Wpedantic)\n";
    text += "endif ()\n";
    text += "\n";
    text += "# A packaged Linux install: the binary, the .desktop entry and the hicolor icons.\n";
    text += "if (UNIX AND NOT APPLE)\n";
    text += "    include(GNUInstallDirs)\n";
    text += "    install(TARGETS " + options.app_name +
            " RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})\n";
    text += "    install(DIRECTORY ${IDENTITY_DIR}/linux/icons/ DESTINATION "
            "${CMAKE_INSTALL_DATADIR}/icons)\n";
    text += "    install(DIRECTORY ${IDENTITY_DIR}/linux/ DESTINATION "
            "${CMAKE_INSTALL_DATADIR}/applications\n";
    text += "            FILES_MATCHING PATTERN \"*.desktop\" PATTERN \"icons\" EXCLUDE)\n";
    text += "endif ()\n";
    return text;
}

// The presets mirror CMakePresets.json's names so the commands in the README match the repo's.
std::string cmake_presets() {
    return R"PRESETS({
  "version": 5,
  "cmakeMinimumRequired": { "major": 3, "minor": 24, "patch": 0 },
  "configurePresets": [
    {
      "name": "dev",
      "displayName": "Ninja Debug",
      "generator": "Ninja",
      "binaryDir": "${sourceDir}/build/dev",
      "cacheVariables": { "CMAKE_BUILD_TYPE": "Debug" }
    },
    {
      "name": "release",
      "displayName": "Ninja Release",
      "generator": "Ninja",
      "binaryDir": "${sourceDir}/build/release",
      "cacheVariables": { "CMAKE_BUILD_TYPE": "Release" }
    }
  ],
  "buildPresets": [
    { "name": "dev", "configurePreset": "dev" },
    { "name": "release", "configurePreset": "release" }
  ]
}
)PRESETS";
}

// The repository's .clang-format (LLVM base, 4 spaces, 100 columns), so a generated project formats
// the same way the framework does. Kept in sync by hand; it is five lines of style, not a contract.
std::string clang_format() {
    return R"FORMAT(---
Language: Cpp
BasedOnStyle: LLVM
Standard: Latest
IndentWidth: 4
TabWidth: 4
UseTab: Never
ColumnLimit: 100
PointerAlignment: Left
ReferenceAlignment: Left
InsertBraces: true
FixNamespaceComments: true
MaxEmptyLinesToKeep: 1
)FORMAT";
}

// Generated output and build trees are never committed (docs/guides/developer-workflow.md).
std::string gitignore(bool library) {
    std::string text = "build/\ngenerated/\n*.user\n";
    if (library) {
        text += "packages/\n";
    }
    return text;
}

// `ui/elements.json`: the custom-element manifest of docs/specs/custom-elements-v1.md. An empty
// list is the documented "no custom elements" project, and it keeps the file valid rather than
// absent.
std::string elements_json() {
    return R"ELEMENTS({
  "elementsVersion": 1,
  "elements": []
}
)ELEMENTS";
}

// The README. It states the five-minute claim's real content: the files, what is proven, and the
// one manual prerequisite (a toolchain), rather than promising a wall-clock number.
std::string readme(const Options& options, std::string_view template_name) {
    std::string text;
    text += "# " + options.app_name + "\n";
    text += "\n";
    text += "Created by `tessera new --template " + std::string(template_name) + "` (issue #77).\n";
    text += "\n";
    text += "## What is here\n";
    text += "\n";
    text += "```text\n";
    text += options.app_name + "/\n";
    text += "|-- tessera.json        project configuration (docs/specs/project-config-v1.md)\n";
    text += "|-- CMakeLists.txt      builds the app against a Tessera checkout or SDK\n";
    text += "|-- CMakePresets.json   dev/release presets\n";
    text += "|-- .clang-format       the framework's formatting\n";
    text += "|-- README.md\n";
    text += "|-- assets/\n";
    text +=
        "|   `-- icon.svg        the app icon master (replace it: docs/guides/app-identity.md)\n";
    text += "|-- src/\n";
    text += "|   |-- main.cpp        entry point (samples/click-demo shape)\n";
    text += "|   |-- App.hpp         developer class, derives from gen::AppBase<App> (ADR-040)\n";
    text += "|   `-- App.cpp\n";
    text += "`-- ui/\n";
    text += "    |-- App.tsx         the UI (JSX/TSX)\n";
    text += "    |-- app.css         the app stylesheet\n";
    text += "    `-- elements.json   custom-element manifest (empty)\n";
    text += "```\n";
    text += "\n";
    text += "`generated/` and `build/` are build output: `tessera_codegen` writes `App.g.hpp` "
            "there and\n";
    text += "they are gitignored. Never edit `App.g.hpp`; change `ui/App.tsx` and regenerate.\n";
    text += "\n";
    text += "## Build it\n";
    text += "\n";
    text += "`tessera new` downloaded nothing, so the framework has to be somewhere already.\n";
    text += "\n";
    text += "```bash\n";
    text += "# Route B (works today): build against a Tessera checkout.\n";
    text += "cmake --preset dev -DTESSERA_SOURCE_DIR=/path/to/Tessera\n";
    text += "cmake --build --preset dev\n";
    text += "./build/dev/" + options.app_name + " --frames 120\n";
    text += "\n";
    text +=
        "# Route A: an installed Tessera SDK providing TesseraConfig.cmake (issue #77 task 2,\n";
    text += "# not released yet).\n";
    text += "cmake --preset dev -DCMAKE_PREFIX_PATH=/path/to/tessera-sdk\n";
    text += "```\n";
    text += "\n";
    text += "Requirements are the framework's (docs/guides/getting-started.md): CMake >= 3.24, a "
            "C++23\n";
    text += "compiler, the Vulkan SDK with `VULKAN_SDK` set and `glslc` on `PATH`, and a font.\n";
    text += "\n";
    text += "## Name, icon and id\n";
    text += "\n";
    text += "The `app` table of `tessera.json` names the app: `displayName` (the name people see, "
            "also the\n";
    text += "window title), `icon` (`assets/icon.svg`: a placeholder mark, replace it with a "
            "square SVG of your\n";
    text += "own), `id` (a placeholder reverse-DNS id: set one you own before you ship), and "
            "optionally\n";
    text += "`publisher`, `description` and `categories`. The build turns them into the Windows "
            "icon, version\n";
    text += "resource and manifest and the Linux `.desktop` entry and icon theme files; "
            "`tessera_identity emit\n";
    text += "--platform android|macos|web` writes the Android, macOS and web files "
            "(docs/guides/app-identity.md).\n";
    text += "\n";
    text += "## Regenerate\n";
    text += "\n";
    text += "```bash\n";
    text += "tessera_codegen --write --out generated --namespace " + options.ns +
            " --root . ui/App.tsx\n";
    text += "```\n";
    text += "\n";
    text += "CMake runs that for you. The developer class `src/App.hpp`/`App.cpp` is written once "
            "and is\n";
    text += "never rewritten by the generator (ADR-040).\n";
    text += "\n";
    text += "## Add a component\n";
    text += "\n";
    text += "1. Create `ui/Widget.tsx`.\n";
    text += "2. Put `// Note: bind::<id>` next to logic that needs developer C++.\n";
    text += "3. Regenerate; the generator scaffolds `Widget.hpp`/`.cpp` into `generated/` once.\n";
    text += "4. A child's header is included by the generated parent from `generated/`, so do not "
            "copy the\n";
    text += "   scaffold into `src/` by hand (two definitions of `Widget`). Add `--dev-dir src` "
            "to the generator\n";
    text +=
        "   command instead: it scaffolds missing developer classes into `src/` and writes none "
        "into\n";
    text += "   `generated/`, and `src/` on the include path is where the parent finds them.\n";
    text += "\n";
    if (template_name == "settings") {
        text += "\n";
        text += "## The component library\n";
        text += "\n";
        text +=
            "This template imports Heading, Divider, Spacer, Stack, Switch, RadioGroup, Radio and "
            "Button from\n";
        text += "the bundled `tessera-ui` package (the `packages` entry of `tessera.json`). CMake "
                "copies the\n";
        text += "package into `packages/` (gitignored) from `-DTESSERA_SOURCE_DIR` or "
                "`-DTESSERA_PACKAGES_DIR`; the\n";
        text += "app loads its stylesheets and the Instrument theme from there at run time, so run "
                "it from the\n";
        text += "project root.\n";
        text += "\n";
    }
    text += "Version control is yours to initialise: `tessera new` does not run `git init`.\n";
    return text;
}

} // namespace

std::vector<std::string> template_names() {
    return {"blank", "counter", "settings"};
}

std::vector<File> project_files(std::string_view template_name, const Options& options) {
    const std::vector<std::string> names = template_names();
    if (std::find(names.begin(), names.end(), template_name) == names.end()) {
        return {};
    }
    const bool library = template_name == "settings";
    const std::vector<std::string> hooks = template_name == "blank"
                                               ? std::vector<std::string>{}
                                               : std::vector<std::string>{"useState"};
    std::vector<File> files;
    files.push_back(file("tessera.json", tessera_json(options, hooks, library)));
    files.push_back(file("CMakeLists.txt", cmake_lists(options, library)));
    files.push_back(file("CMakePresets.json", cmake_presets()));
    files.push_back(file(".clang-format", clang_format()));
    files.push_back(file(".gitignore", gitignore(library)));
    files.push_back(file("README.md", readme(options, template_name)));
    files.push_back(file("assets/icon.svg", std::string(identity::default_icon_svg())));
    files.push_back(file("ui/App.tsx", app_tsx(template_name)));
    files.push_back(file("ui/app.css", app_css(options.app_name, template_name)));
    files.push_back(file("ui/elements.json", elements_json()));
    files.push_back(file("src/App.hpp", app_header(options)));
    files.push_back(file("src/App.cpp", app_source()));
    files.push_back(file("src/main.cpp", main_source(options, library)));
    return files;
}

} // namespace tessera::generator