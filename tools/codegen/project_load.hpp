// SPDX-License-Identifier: MIT

#pragma once

#include "scene_project.hpp"

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// The one host loader that turns a project FOLDER into the `ProjectInput` every preview surface
// evaluates -- the CLI capture (`tessera_preview --project`), the MCP project tools, and the
// native scene CLIs. The Studio stages the same value from the page (`wasm_project_stage`), so
// it is the mirror, not a second definition: both fill entry, salt, packages, theme, catalog and
// services from `tessera.json` by the same fields.
//
// Rules, all of them the codegen driver's (`project_config.cpp`):
//   * entry is `app.entry` and salt is `app.namespace` -- never a top-level `entry`, never a
//     first-file fallback. A config that is present but names neither is an error the caller
//     prints, not a silent default;
//   * `packages`, `assets.theme`, `i18n.catalogDir`/`defaultLocale` and `ui/services.json` are
//     read from the walked listing, through the walk's own verdict, so a symlink never smuggles
//     a read outside the root (the MCP rule, issue #1484);
//   * every listed readable file is confined to the canonical root and capped by the shared
//     `tessera::schema` limits; `node_modules` and dot directories are pruned, links inside the
//     root are listed but never read.
// A missing `tessera.json` is an error naming the folder -- there is no entry to preview.
namespace tessera::compiler::codegen::cli {

// What a loaded folder carries beyond the borrowed project: the salt (`app.namespace`, or the
// caller's override when non-empty) the ids are hashed with, and the config facts the folder
// tools still need (`codegen.outDir` for `generate`). The project itself is taken through
// `input()`, which rebuilds its spans against the owned strings on every call -- the same
// arrangement `ProjectStage::input()` uses for the Wasm stage -- so a move of this value (the
// `std::expected` return above all) can never leave a span pointing at a moved-from string:
// call `input()` again after any move, and keep the result only while this value lives unmoved.
struct LoadedProject {
    OwnedProject owned;
    std::string salt;
    std::string out_dir = "generated";
    std::string theme_text;
    std::string theme_id;
    std::string catalog_path;
    // The spans `input()` returns, rebuilt per call (mutable, as in `ProjectStage`).
    mutable std::vector<ProjectFile> source_views;
    mutable std::vector<ProjectFile> stylesheet_views;
    mutable std::vector<ProjectPackage> package_views;

    [[nodiscard]] ProjectInput input() const;
};

struct ProjectLoadError {
    std::string code; // `TESSERA_SEC_*` for confinement/limits, `TESSERA_PROJECT_*` otherwise
    std::string message;
};

// Loads `root` (a directory) as a whole project. `salt_override`, when non-empty, wins over
// `app.namespace` (the `--salt` flag); otherwise the namespace is required, as the driver
// requires it. `component` is not resolved here -- selection stays evaluate's job.
//
// The configured package roots are not walked and do not count against the project's limits: only
// the package files the sources import are read (project_load_packages.hpp). A package the project
// does not hold is read from `packages_dir` (empty: `default_packages_dir()`), the folder a native
// build stages it from.
[[nodiscard]] std::expected<LoadedProject, ProjectLoadError>
load_project_folder(const std::filesystem::path& root, std::string_view salt_override = {},
                    const std::filesystem::path& packages_dir = {});

// `TESSERA_PACKAGES_DIR` from the environment, else the `packages/` folder of the checkout this
// tool was built from.
[[nodiscard]] std::filesystem::path default_packages_dir();

// The same load over an already-walked listing: the MCP server walks once per tool call for
// `list_files` and reuses the verdict here, so the two never disagree about which files count.
// `files` are the project's readable texts keyed by project-relative path (the caller read them
// through its own confinement); `config_text` is `tessera.json`'s text or empty when absent.
[[nodiscard]] std::expected<LoadedProject, ProjectLoadError>
project_from_files(const std::vector<std::pair<std::string, std::string>>& files,
                   std::string_view config_text, std::string_view salt_override = {});

} // namespace tessera::compiler::codegen::cli
