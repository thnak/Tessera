// SPDX-License-Identifier: MIT

#pragma once

#include "new_project.hpp"

#include <string>
#include <string_view>
#include <vector>

// The template bodies, split across translation units so each stays reviewable: the project and
// build files (tessera.json, CMake, README) in `new_project_templates.cpp`, the UI and developer
// class (`ui/App.tsx`, `src/App.hpp`) in `new_project_app_source.cpp`, and the entry point
// (`src/main.cpp`) in `new_project_main.cpp`. All are pure text: no filesystem, no clock, no
// environment.
namespace tessera::generator::internal {

// The project's `CMakeLists.txt` (new_project_cmake.cpp). `library` is the `settings` shape, which
// stages the bundled component library and compiles its generated components into the app.
[[nodiscard]] std::string cmake_lists(const Options& options, bool library);

// --- the app sources (new_project_app_source.cpp) -----------------------------------------------

// The `settings` template (new_project_settings.cpp): the library components its page imports (the
// CMake file lists their generated outputs), the page and its frame stylesheet.
[[nodiscard]] const std::vector<std::string>& settings_components();
[[nodiscard]] std::string settings_tsx();
[[nodiscard]] std::string settings_css();

// `ui/App.tsx` for a template. `counter` and `settings` pick their own; every other name is blank.
[[nodiscard]] std::string app_tsx(std::string_view template_name);

// `ui/app.css`: the stylesheet `ui.styles` names.
[[nodiscard]] std::string app_css(std::string_view app_name, std::string_view template_name);

// `src/App.hpp` / `src/App.cpp`: the ADR-040 developer class.
[[nodiscard]] std::string app_header(const Options& options);
[[nodiscard]] std::string app_source(const Options& options);

// `src/main.cpp`: the app-window entry point (the samples/click-demo shape, new_project_main.cpp).
// `library` is the `settings` shape: the library sheets and the Instrument theme load first.
[[nodiscard]] std::string main_source(const Options& options, bool library);

} // namespace tessera::generator::internal
