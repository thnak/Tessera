// SPDX-License-Identifier: MIT

#pragma once

#include "scene_project.hpp"

#include <string>
#include <string_view>
#include <vector>

// The project a browser module is previewing, staged one file at a time.
//
// A C ABI cannot take a project as an argument without a parser in the module or an array of
// pointers the page has to allocate in the Wasm heap. Staging avoids both: the page calls
// `tessera_project_begin`, then `tessera_project_add_source` / `tessera_project_add_stylesheet`
// once per file and `tessera_project_set_entry`, and every later export (`tessera_scene_json`,
// `tessera_canvas_apply`, `tessera_diagnostics_json`, ...) reads the staged project. Each string
// crosses the boundary once, as a plain `const char*` the JS glue already knows how to marshal.
//
// Each Wasm module holds its own stage (a module is its own program), so the page stages into the
// module it is about to call. A stage is a value: the strings are copied in, so the views
// `input()` returns stay valid until the next `begin()` or `add_*`.
namespace tessera::compiler::codegen::cli {

class ProjectStage {
public:
    void begin();
    void set_entry(std::string_view path);
    void add_source(std::string_view path, std::string_view text);
    void add_stylesheet(std::string_view path, std::string_view text);
    // The text of the project's `ui/services.json`; empty for a project with none.
    void set_services_manifest(std::string_view text);
    // The text of the project's default-locale catalog and the locale tag it is written in; empty
    // text for a project with none.
    void set_catalog(std::string_view text, std::string_view locale);
    // The text of the project's theme asset and the id of the active theme (#1193); empty text for
    // a project with none.
    void set_theme(std::string_view text, std::string_view theme_id);
    // The project path of the default-locale catalog, which makes the diagnostics report unused
    // keys on it (#1197).
    void set_catalog_path(std::string_view path);
    // The catalog of the locale the preview formats with when it is not the default (#1197).
    void set_preview_catalog(std::string_view text, std::string_view locale);
    // One package root of `tessera.json` (`packages`): a bare specifier (`mykit/Widget`, or the
    // bare name for its index) resolves inside `root`, exactly as the host loader stages it.
    // Staging the same name twice replaces its root, mirroring `add_source`.
    void add_package(std::string_view name, std::string_view root);

    // True once an entry has been named. A stage with no entry previews nothing, and the
    // exports say so instead of choosing a file.
    [[nodiscard]] bool has_entry() const noexcept {
        return !entry_.empty();
    }
    // Views into this stage. Valid until the next mutation.
    [[nodiscard]] ProjectInput input() const;

private:
    struct Entry {
        std::string path;
        std::string text;
    };
    std::vector<Entry> sources_;
    std::vector<Entry> stylesheets_;
    std::vector<std::pair<std::string, std::string>> packages_;
    std::string entry_;
    std::string services_manifest_;
    std::string catalog_;
    std::string catalog_locale_;
    std::string theme_asset_;
    std::string theme_id_;
    std::string catalog_path_;
    std::string preview_catalog_;
    std::string preview_locale_;
    // Rebuilt by `input()`; a member so the returned spans have somewhere to live.
    mutable std::vector<ProjectFile> source_views_;
    mutable std::vector<ProjectFile> stylesheet_views_;
    mutable std::vector<ProjectPackage> package_views_;
};

// The one stage of this module, which the shared exports in `wasm_project_exports.cpp` fill and the
// module's own exports read.
ProjectStage& project_stage();

} // namespace tessera::compiler::codegen::cli
