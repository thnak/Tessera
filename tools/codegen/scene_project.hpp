// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The data types of a whole-project preview, in a header with no compiler or IR include so the
// stylesheet side of the preview (`scene_stylesheet.hpp`, also built into the diagnostics module)
// can name them without pulling the lowering in.
namespace tessera::compiler::codegen::cli {

// One file of a project the page holds in memory: its canonical project-relative POSIX path and its
// text. The views are borrowed for the duration of one call.
struct ProjectFile {
    std::string_view path;
    std::string_view text;
};

// One package root of the project (`packages` of tessera.json, docs/specs/project-config-v1.md):
// a bare specifier (`tessera-ui/Button`, or `tessera-ui` for its index) resolves inside `root`,
// exactly as the codegen driver's `lower_project` resolves it. Spelled here rather than as
// `lowering::PackageRoot` so this header stays free of compiler includes (see the file comment);
// `evaluate_project` / `diagnose_project` convert the span one-to-one.
struct ProjectPackage {
    std::string_view name;
    std::string_view root; // project-relative POSIX directory, no leading `./`
};

// A whole project, as the studio holds it: every source file, every stylesheet, and the entry the
// preview starts from (`app.entry` of tessera.json). Nothing here has a default: a project with no
// entry has nothing to preview, and `evaluate_project()` says so rather than choosing a file.
struct ProjectInput {
    std::span<const ProjectFile> sources;
    std::span<const ProjectFile> stylesheets;
    std::string_view entry;
    // The text of the project's `ui/services.json` (docs/specs/services-manifest-v1.md), or empty
    // when it has none. A project with no manifest rejects `useService<T>()`, so a page that
    // previews a project that uses services must stage it.
    std::string_view services_manifest{};
    // The text of the project's default-locale catalog
    // (`<i18n.catalogDir>/<i18n.defaultLocale>.json`, docs/specs/i18n-v1.md section 8.1), or empty
    // when it has none. With it the preview shows the pattern's text for a `t("key")` instead of
    // the key, and the key check of the CLI applies (docs/specs/store-i18n-shims-v1.md section 4.2,
    // #1105, #1120).
    std::string_view catalog{};
    // The default locale tag the catalog is written in; its language selects the plural rules.
    // Empty means `en`.
    std::string_view catalog_locale{};
    // The text of the project's theme asset (assets.theme of tessera.json, stylesheet-v1 section
    // 9.1) and the id of the active theme, or empty when it has none (#1193). With it the scene
    // snapshot resolves var(--token) as the canvas and a native build do. An asset that does not
    // parse is ignored here (the canvas reports the refusal); the id falls back to the asset's
    // start theme when it names none. It is NOT part of OwnedProject: the canvas session applies a
    // theme edit in place (#1182) rather than re-evaluating, so the theme is not evaluation
    // identity.
    std::string_view theme_asset{};
    std::string_view theme_id{};
    // The project path of the default-locale catalog (#1197). With it `diagnose_project` also reads
    // every source (not only the entry's reachable files) and reports each catalog key no `t()`
    // reads as a `TESSERA_I18N_UNUSED_KEY` warning on this file. Empty keeps the document as it
    // was.
    std::string_view catalog_path{};
    // The catalog of the locale the preview formats with, when it is not the default one (#1197),
    // and its locale tag. A key it lacks falls back to `catalog`, as the runtime's fallback chain
    // does; the key check and the unused-key report always use `catalog`.
    std::string_view preview_catalog{};
    std::string_view preview_locale{};
    // The project's package roots (`packages` of tessera.json). The host loaders (CLI/MCP) and
    // the Studio stage (`wasm_project_stage`) fill it from the same config the codegen driver
    // reads, and evaluation identity includes it: the same entry under a different package table
    // is a different program.
    std::span<const ProjectPackage> packages{};
    // Sheets the program around the tree attaches in code (a developer's C++ that loads CSS): they
    // are in force without an import, before the imported ones.
    std::span<const ProjectFile> host_stylesheets{};
};

// A stylesheet the entry reaches, with the bytes it was given. `path` is canonical, so a diagnostic
// names the file the author edits.
struct SheetUse {
    std::string path;
    std::string text;
};

// A project by value, comparable with a borrowed one. A session that decides "is this the program I
// am already running?" keeps the last project's bytes, because the views of `ProjectInput` belong
// to the caller and are gone by the next call. Paths are compared as given: a caller passes one
// spelling for one file, and a different spelling is a different program to the ids it hashes.
struct OwnedProject {
    std::vector<std::pair<std::string, std::string>> sources;
    std::vector<std::pair<std::string, std::string>> stylesheets;
    std::string entry;
    std::string services_manifest;
    std::string catalog;
    std::string catalog_locale;
    std::string preview_catalog;
    std::string preview_locale;
    std::vector<std::pair<std::string, std::string>> packages;
    std::vector<std::pair<std::string, std::string>> host_stylesheets;

    [[nodiscard]] static OwnedProject of(const ProjectInput& input) {
        OwnedProject out;
        for (const ProjectFile& file : input.sources) {
            out.sources.emplace_back(std::string(file.path), std::string(file.text));
        }
        for (const ProjectFile& file : input.stylesheets) {
            out.stylesheets.emplace_back(std::string(file.path), std::string(file.text));
        }
        out.entry = std::string(input.entry);
        out.services_manifest = std::string(input.services_manifest);
        out.catalog = std::string(input.catalog);
        out.catalog_locale = std::string(input.catalog_locale);
        out.preview_catalog = std::string(input.preview_catalog);
        out.preview_locale = std::string(input.preview_locale);
        for (const ProjectPackage& package : input.packages) {
            out.packages.emplace_back(std::string(package.name), std::string(package.root));
        }
        for (const ProjectFile& file : input.host_stylesheets) {
            out.host_stylesheets.emplace_back(std::string(file.path), std::string(file.text));
        }
        return out;
    }

    [[nodiscard]] bool same_as(const ProjectInput& input) const {
        if (entry != input.entry || services_manifest != input.services_manifest ||
            catalog != input.catalog || catalog_locale != input.catalog_locale ||
            preview_catalog != input.preview_catalog || preview_locale != input.preview_locale ||
            sources.size() != input.sources.size() ||
            stylesheets.size() != input.stylesheets.size() ||
            packages.size() != input.packages.size() ||
            host_stylesheets.size() != input.host_stylesheets.size()) {
            return false;
        }
        for (std::size_t index = 0; index < host_stylesheets.size(); ++index) {
            if (host_stylesheets[index].first != input.host_stylesheets[index].path ||
                host_stylesheets[index].second != input.host_stylesheets[index].text) {
                return false;
            }
        }
        for (std::size_t index = 0; index < packages.size(); ++index) {
            if (packages[index].first != input.packages[index].name ||
                packages[index].second != input.packages[index].root) {
                return false;
            }
        }
        for (std::size_t index = 0; index < sources.size(); ++index) {
            if (sources[index].first != input.sources[index].path ||
                sources[index].second != input.sources[index].text) {
                return false;
            }
        }
        for (std::size_t index = 0; index < stylesheets.size(); ++index) {
            if (stylesheets[index].first != input.stylesheets[index].path ||
                stylesheets[index].second != input.stylesheets[index].text) {
                return false;
            }
        }
        return true;
    }
};

} // namespace tessera::compiler::codegen::cli
