// SPDX-License-Identifier: MIT

// The app sources `tessera new` writes: the UI (`ui/App.tsx`), its stylesheet and the ADR-040
// developer class (issue #77). The entry point (`src/main.cpp`) lives in new_project_main.cpp.
//
// This is the half of the scaffold a user edits, separated from the project/build half in
// new_project_templates.cpp so each file stays reviewable. Both are pure text: the output depends
// on the template name and `Options` alone, and nothing here reads the clock, the environment or
// the filesystem.
//
// `src/main.cpp` follows samples/click-demo rather than the `tessera::App`/`AppConfig::from_file`
// snippet in docs/guides/project-generator.md: that API does not exist in include/tessera/ (the
// guide is marked "design only"), so scaffolding it would produce a project that cannot compile.

#include "new_project_internal.hpp"

#include <string>
#include <string_view>

namespace tessera::generator::internal {
// The developer class of ADR-040. A template with no `// Note: bind::` marker needs no member, so
// this is the whole file; adding one is exactly the `add component` step of
// docs/guides/developer-workflow.md section 3.
std::string app_header(const Options& options) {
    std::string text;
    text += "// SPDX-License-Identifier: MIT\n";
    text += "//\n";
    text += "// Developer-owned (ADR-040). The generated base App.g.hpp is rewritten by\n";
    text += "// `tessera_codegen`; this class never is. Add one member per `// Note: bind::<id>`\n";
    text += "// marker in ui/App.tsx.\n";
    text += "#pragma once\n";
    text += "\n";
    text += "#include \"App.g.hpp\"\n";
    text += "\n";
    text += "namespace " + options.ns + " {\n";
    text += "\n";
    text += "class App final : public gen::AppBase<App> {\n";
    text += "private:\n";
    text += "    friend struct gen::AppBase<App>;\n";
    text += "};\n";
    text += "\n";
    text += "// The generated base's member bodies are compiled once, in App.cpp.\n";
    text += "extern template struct gen::AppBase<App>;\n";
    text += "\n";
    text += "} // namespace " + options.ns + "\n";
    return text;
}

std::string app_source(const Options& options) {
    // No binding to define yet; the file holds the one instantiation of the generated base.
    std::string text;
    text += "// SPDX-License-Identifier: MIT\n";
    text += "//\n";
    text += "// Developer-owned (ADR-040). Define the members App.hpp declares here; the class has "
            "none "
            "yet.\n";
    text += "\n";
    text += "#include \"App.hpp\"\n";
    text += "\n";
    text += "namespace " + options.ns + " {\n";
    text += "\n";
    text += "template struct gen::AppBase<App>;\n";
    text += "\n";
    text += "} // namespace " + options.ns + "\n";
    return text;
}

// The entry point: the app-window path of samples/click-demo, which is the shipped public API.
// The generated component is built into a scene root, the project's stylesheet is compiled, and the
// window host runs the frame loop.
// --- templates ---------------------------------------------------------------------------------

namespace {

// `blank`: the smallest correct project. One component, one `Text`, no state, no hooks.
std::string blank_tsx() {
    return R"TSX(// SPDX-License-Identifier: MIT
//
// The app UI. `tessera_codegen` turns this file into App.g.hpp (ADR-040); the developer half is
// src/App.hpp. Change the tree here, then rebuild.

export function App() {
  return <View className="app"><Text className="app-title">Hello, Tessera</Text></View>;
}
)TSX";
}

// `counter`: one component with `useState` and inline setters, so `--template` is a real choice.
std::string counter_tsx() {
    return R"TSX(// SPDX-License-Identifier: MIT
//
// The app UI: one component holding one `useState` cell. `tessera_codegen` turns this file into
// App.g.hpp (ADR-040); the developer half is src/App.hpp. The inline setters need no `bind::`
// marker, so the developer class stays empty until you add C++ behavior of your own.

export function App() {
  const [count, setCount] = useState<int>(0);

  return (
    <View className="app">
      <Text className="app-title">Count: {count}</Text>
      <View className="app-row">
        <Button onClick={() => setCount(count + 1)}>Add</Button>
        <Button onClick={() => setCount(0)}>Reset</Button>
      </View>
    </View>
  );
}
)TSX";
}

} // namespace

// Type selectors would need no metadata; these are class selectors, as samples/gallery uses, so the
// sheet is written the way a real app stylesheet is.
std::string app_css(std::string_view app_name, std::string_view template_name) {
    if (template_name == "settings") {
        return settings_css();
    }
    std::string text;
    text += "/* SPDX-License-Identifier: MIT */\n";
    text += "\n";
    text += "/* " + std::string(app_name) + "'s stylesheet (ui.styles in tessera.json). */\n";
    text += "\n";
    text += ".app {\n";
    text += "  display: flex;\n";
    text += "  flex-direction: column;\n";
    text += "  padding: 24px;\n";
    text += "  background-color: #0b1220;\n";
    text += "  color: #e2e8f0;\n";
    text += "}\n";
    text += "\n";
    text += ".app-title {\n";
    text += "  font-size: 20px;\n";
    text += "  margin-bottom: 12px;\n";
    text += "}\n";
    text += "\n";
    text += ".app-row {\n";
    text += "  display: flex;\n";
    text += "  flex-direction: row;\n";
    text += "}\n";
    text += "\n";
    text += "Button {\n";
    text += "  width: 110px;\n";
    text += "  height: 34px;\n";
    text += "  margin-right: 10px;\n";
    text += "  border-radius: 8px;\n";
    text += "  background-color: #2563eb;\n";
    text += "}\n";
    text += "\n";
    text += "Button:hover {\n";
    text += "  background-color: #1d4ed8;\n";
    text += "}\n";
    return text;
}

std::string app_tsx(std::string_view template_name) {
    if (template_name == "settings") {
        return settings_tsx();
    }
    return template_name == "counter" ? counter_tsx() : blank_tsx();
}

} // namespace tessera::generator::internal