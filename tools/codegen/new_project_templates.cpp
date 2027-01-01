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
    text += "  \"schemaVersion\": 3,\n";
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
    text += "## Styles\n";
    text += "\n";
    text += "The build compiles `ui/app.css` into the app (`APP_STYLESHEETS` in "
            "`CMakeLists.txt`), so\n";
    text += "nothing parses CSS at launch. Rebuild after editing a stylesheet.\n";
    text += "\n";
    text += "## Regenerate\n";
    text += "\n";
    text += "```bash\n";
    text += "tessera_codegen --write --out generated --namespace " + options.ns +
            " --root . --stylesheets build/dev/stylesheets.txt ui/App.tsx\n";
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
            "Button (which draws a Spinner) from\n";
        text += "the bundled `tessera-ui` package (the `packages` entry of `tessera.json`). CMake "
                "copies the\n";
        text += "package into `packages/` (gitignored) from `-DTESSERA_SOURCE_DIR` or "
                "`-DTESSERA_PACKAGES_DIR`. Edits\n";
        text += "to that copy are kept; to commit them, drop `packages/` from `.gitignore`. The "
                "build compiles\n";
        text +=
            "its stylesheets into the app; the Instrument theme is read from there at run time, "
            "so run it\n";
        text += "from the project root.\n";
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
    files.push_back(file("CMakeLists.txt", internal::cmake_lists(options, library)));
    files.push_back(file("CMakePresets.json", cmake_presets()));
    files.push_back(file(".clang-format", clang_format()));
    files.push_back(file(".gitignore", gitignore(library)));
    files.push_back(file("README.md", readme(options, template_name)));
    files.push_back(file("assets/icon.svg", std::string(identity::default_icon_svg())));
    files.push_back(file("ui/App.tsx", app_tsx(template_name)));
    files.push_back(file("ui/app.css", app_css(options.app_name, template_name)));
    files.push_back(file("ui/elements.json", elements_json()));
    files.push_back(file("src/App.hpp", app_header(options)));
    files.push_back(file("src/App.cpp", app_source(options)));
    files.push_back(file("src/main.cpp", main_source(options, library)));
    return files;
}

} // namespace tessera::generator