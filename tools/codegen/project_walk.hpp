// SPDX-License-Identifier: MIT

#pragma once

#include "catalog_keys.hpp"
#include "project_walk_paths.hpp"
#include "scene_project.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/compiler/services/manifest.hpp"

#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Which files of a project a preview compiles, decided once.
//
// The studio holds a project in memory (`ProjectInput`), and two consumers need to answer "what
// does the entry reach?": `evaluate_project()` (the scene) and `diagnose_project()` (the
// diagnostics document). If each walked the imports itself they would eventually disagree about a
// file, and the page would show a diagnostic for a file the preview never compiled, or a preview of
// a file the diagnostics never read. So the walk is here, header-only so both the diagnostics
// module (which links no scene code) and the scene module use the same bytes of it.
//
// The walk is demand-driven: it parses the entry, then each project file an import names, depth
// first in source order. A file nothing imports is never parsed, which is what keeps a half-typed
// unrelated file from blanking the preview. A sheet lands at its first import, which is the web's
// import-graph cascade order and the native build's.
namespace tessera::compiler::codegen::cli {

namespace detail {
// How many files deep a chain of helper imports is followed.
inline constexpr std::size_t kMaxHelperImportChain = 32;
} // namespace detail

// One parsed project file. Heap-allocated and never moved: the map views the text, the analysis
// views the parse tree, and `lowering::ModuleSource` holds pointers to all three.
struct WalkUnit {
    std::string path;
    tessera::compiler::jsx::ModuleParseResult parsed;
    std::unique_ptr<tessera::compiler::jsx::SourceMap> map;
    // The custom-hook and shim expansion that runs between the parse and the rules, as in the
    // driver (custom-hooks-v1.md section 4): without it a store, a router or an i18n hook would be
    // an unknown hook in the preview that the native build accepts.
    tessera::compiler::jsx::ExpansionMetrics expansion;
    tessera::compiler::rules::AnalyzedModule analyzed;
    // The first error the expansion reported (an unknown i18n key, a malformed shim form), with its
    // span, when that is what stopped the walk (#1194): the diagnostics document names it instead
    // of the generic "does not analyse" line.
    std::optional<tessera::compiler::jsx::Diagnostic> expansion_error;
    // The expansion's warnings (an approximated tag, a dropped `<source>`), which stop nothing.
    std::vector<tessera::compiler::jsx::Diagnostic> expansion_warnings;
};

// Why the walk stopped. `file` is the project file the failure is in.
struct WalkFailure {
    enum class Kind { Parse, Analyze, Import, Stylesheet, Manifest, Catalog };
    Kind kind = Kind::Parse;
    std::string file;
    std::string message;
};

class ProjectWalk {
public:
    explicit ProjectWalk(const ProjectInput& input)
        : input_(input) {}

    // Walks from the entry. False when `failure()` is set; `units()` then holds the files parsed
    // before the stop, and `failed_unit()` the one that failed to parse or analyse, if that was it.
    bool run() {
        if (!load_services_manifest() || !load_catalog_keys()) {
            return false;
        }
        const std::string entry = normalize_project_path(input_.entry);
        const ProjectFile* file = find_file(input_.sources, entry);
        if (file == nullptr) {
            return false;
        }
        return visit(*file) != nullptr;
    }

    [[nodiscard]] bool has_entry() const {
        const std::string entry = normalize_project_path(input_.entry);
        return !entry.empty() && find_file(input_.sources, entry) != nullptr;
    }
    [[nodiscard]] const std::optional<WalkFailure>& failure() const noexcept {
        return failure_;
    }
    [[nodiscard]] const std::vector<std::unique_ptr<WalkUnit>>& units() const noexcept {
        return units_;
    }
    [[nodiscard]] const std::vector<SheetUse>& sheets() const noexcept {
        return sheets_;
    }
    // The unit whose parse or analysis failed; null for an import or stylesheet failure.
    [[nodiscard]] const WalkUnit* failed_unit() const noexcept {
        return failed_.get();
    }
    std::vector<SheetUse> take_sheets() {
        return std::move(sheets_);
    }

private:
    // The project-relative key a bare specifier names through a configured package root, or empty
    // when the walk must not chase it as a file: `pkg/Sub` is `<root>/Sub`, a bare `pkg` is
    // `<root>/index` -- the lowering's rule (`resolve_project_file`), so walk and lowering reach
    // the same files. `"tessera"`/`"react"` are built in and never package imports.
    //
    // `tessera-ui` is the one subtle name: the lowering answers it from the bundled registry
    // unless the project stages its own copy under the configured root (`project_stages_under`
    // in module_lowering.cpp). Every shipped sample configures `packages/tessera-ui` without
    // carrying the folder, so the walk chases the library as files only when a source stands
    // under that root (`chase_or_bundled` below); before this it failed `tessera-ui/Button` as
    // a missing file while the lowering never saw it. Ordinary packages always chase.
    [[nodiscard]] std::string package_key(std::string_view specifier) const {
        if (specifier == "tessera" || specifier == "react") {
            return {};
        }
        constexpr std::string_view kLibrary = "tessera-ui";
        for (const ProjectPackage& package : input_.packages) {
            std::string key;
            if (specifier == package.name) {
                key = tessera::compiler::lowering::join_project_path(package.root, "index");
            } else if (specifier.size() > package.name.size() &&
                       specifier.compare(0, package.name.size(), package.name) == 0 &&
                       specifier[package.name.size()] == '/') {
                key = tessera::compiler::lowering::join_project_path(
                    package.root, specifier.substr(package.name.size() + 1));
            } else {
                continue;
            }
            return chase_or_bundled(package.name == kLibrary, package.root, key);
        }
        return {};
    }

    // Whether the walk chases `key` as a project file: always for ordinary packages; for the
    // library name only when the configured root stages sources (the lowering's condition).
    [[nodiscard]] std::string chase_or_bundled(bool library, std::string_view root,
                                               const std::string& key) const {
        if (!library) {
            return key;
        }
        for (const ProjectFile& file : input_.sources) {
            const std::string path = normalize_project_path(file.path);
            if (path.size() > root.size() && path.compare(0, root.size(), root) == 0 &&
                path[root.size()] == '/') {
                return key;
            }
        }
        return {};
    }

    // Parses the staged `ui/services.json` once; an empty text is a project with no services. The
    // reader's own code, pointer and message are the failure, so a page shows the same text the CLI
    // prints for the same file.
    bool load_services_manifest() {
        if (input_.services_manifest.empty() || services_.has_value()) {
            return true;
        }
        auto parsed =
            tessera::compiler::services::parse_services_manifest(input_.services_manifest);
        if (!parsed) {
            fail(WalkFailure::Kind::Manifest, "ui/services.json",
                 "ui/services.json: " + parsed.error().code + ": " + parsed.error().message +
                     " (at " + parsed.error().pointer + ")");
            return false;
        }
        services_ = std::move(*parsed);
        return true;
    }

    // The staged default-locale catalog's ids, so a `t("key")` is checked against them as the CLI
    // does (store-i18n-shims-v1.md section 4.2, #1120). No catalog means no check: a project with
    // none only has its keys checked to be literals.
    bool load_catalog_keys() {
        if (input_.catalog.empty() || catalog_keys_.has_value()) {
            return true;
        }
        auto keys = internal::parse_catalog_keys(input_.catalog);
        if (!keys) {
            fail(WalkFailure::Kind::Catalog, "catalog", "catalog: " + keys.error());
            return false;
        }
        catalog_keys_ = std::move(*keys);
        return true;
    }

    void fail(WalkFailure::Kind kind, std::string file, std::string message) {
        if (!failure_) {
            failure_ = WalkFailure{kind, std::move(file), std::move(message)};
        }
    }

    // #1034: a name read as `Color.Red` that a project file declares as an enum or `as const`
    // object is only known once that file is parsed, so the importer is parsed again with it. A
    // file that reads no imported name as a namespace costs nothing.
    static void seed_imported_namespaces(std::span<const ProjectFile> sources,
                                         const ProjectFile& file, const std::string& path,
                                         tessera::compiler::jsx::ModuleParseResult& parsed) {
        namespace jsx = tessera::compiler::jsx;
        jsx::NamespaceTable table;
        for (const jsx::ModuleItem& item : parsed.root->items) {
            if (!jsx::reads_imported_namespace(*parsed.root, item) || !is_relative(item.source)) {
                continue;
            }
            const std::string key =
                tessera::compiler::lowering::join_project_path(directory_of(path), item.source);
            const ProjectFile* target = find_import_target(sources, key);
            if (target == nullptr) {
                continue;
            }
            const jsx::ModuleParseResult declaring = jsx::parse_module(target->text);
            if (declaring.root != nullptr) {
                jsx::collect_imported_namespaces(*parsed.root, *declaring.root, item.source, table);
            }
        }
        if (!table.empty()) {
            jsx::FrontEndOptions options;
            options.imported_namespaces = &table;
            parsed = jsx::parse_module(file.text, jsx::Limits{}, options);
        }
    }

public:
    // One source parsed the way the walk parses it, imported namespaces seeded, for a pass over
    // sources the walk did not reach (the unused-catalog-key report, #1202). Null root on failure.
    static tessera::compiler::jsx::ModuleParseResult
    parse_source(std::span<const ProjectFile> sources, const ProjectFile& file) {
        tessera::compiler::jsx::ModuleParseResult parsed =
            tessera::compiler::jsx::parse_module(file.text);
        if (parsed.root != nullptr) {
            seed_imported_namespaces(sources, file, normalize_project_path(file.path), parsed);
        }
        return parsed;
    }

private:
    WalkUnit* visit(const ProjectFile& file) {
        namespace jsx = tessera::compiler::jsx;
        namespace lowering = tessera::compiler::lowering;
        namespace rules = tessera::compiler::rules;
        const std::string path = normalize_project_path(file.path);
        for (const std::unique_ptr<WalkUnit>& known : units_) {
            if (known->path == path) {
                return known.get();
            }
        }
        auto unit = std::make_unique<WalkUnit>();
        unit->path = path;
        unit->parsed = jsx::parse_module(file.text);
        if (unit->parsed.root != nullptr) {
            seed_imported_namespaces(input_.sources, file, path, unit->parsed);
        }
        if (unit->parsed.root == nullptr || unit->parsed.has_errors()) {
            fail(WalkFailure::Kind::Parse, path, path + " does not parse");
            failed_ = std::move(unit);
            return nullptr;
        }
        unit->map = std::make_unique<jsx::SourceMap>(file.text);
        // The imports as written: the expansion drops a store import from the tree (its names are
        // rewritten into service calls), but the declaring file is still part of the project and
        // has to be walked, or its record type and its `stores` entry never reach the lowering.
        std::vector<ImportRef> imports;
        std::set<std::string> binding{path};
        bind_helper_imports(*unit->parsed.root, path, binding);
        for (const jsx::ModuleItem& item : unit->parsed.root->items) {
            if (item.kind == jsx::ItemKind::Import || item.kind == jsx::ItemKind::ReExport) {
                imports.push_back(ImportRef{item.kind, item.source, item.side_effect,
                                            !item.css_module_binding.empty()});
            }
        }
        bind_store_imports(*unit, path);
        jsx::DiagnosticSink expansion_sink(*unit->map, jsx::Limits{});
        jsx::FrontEndOptions expansion_options;
        expansion_options.catalog_keys = catalog_keys_ ? &*catalog_keys_ : nullptr;
        unit->expansion = jsx::expand_custom_hooks(*unit->parsed.root, *unit->map,
                                                   expansion_options, expansion_sink);
        for (const jsx::Diagnostic& diagnostic : expansion_sink.diagnostics()) {
            if (diagnostic.severity == jsx::Severity::Error) {
                fail(WalkFailure::Kind::Analyze, path,
                     path + " does not analyse: " + std::string(diagnostic.code) + ": " +
                         diagnostic.message);
                unit->expansion_error = diagnostic;
                failed_ = std::move(unit);
                return nullptr;
            }
            unit->expansion_warnings.push_back(diagnostic);
        }
        unit->analyzed =
            rules::analyze_module(*unit->parsed.root, *unit->map, jsx::Limits{}, nullptr,
                                  &unit->expansion.call_sites, services_ ? &*services_ : nullptr);
        if (unit->analyzed.has_errors()) {
            fail(WalkFailure::Kind::Analyze, path, path + " does not analyse");
            failed_ = std::move(unit);
            return nullptr;
        }
        WalkUnit* raw = unit.get();
        units_.push_back(std::move(unit));
        for (const ImportRef& item : imports) {
            if (item.source.empty()) {
                continue;
            }
            // A bare specifier names a file of a configured package root, or nothing the walk
            // chases: `tessera`/`react` are built in and a bundled `tessera-ui` is the lowering's
            // registry, so both stay unvisited exactly as before packages were staged.
            const std::string key =
                is_relative(item.source)
                    ? lowering::join_project_path(directory_of(path), item.source)
                    : package_key(item.source);
            if (key.empty()) {
                continue;
            }
            if (item.kind == jsx::ItemKind::Import && (item.side_effect || item.css_module)) {
                if (!add_sheet(key, path)) {
                    return nullptr;
                }
                continue;
            }
            const ProjectFile* target = find_import_target(input_.sources, key);
            if (target == nullptr) {
                fail(WalkFailure::Kind::Import, path,
                     path + ": import `" + item.source + "` does not name a file of this project");
                return nullptr;
            }
            if (visit(*target) == nullptr) {
                return nullptr;
            }
        }
        return raw;
    }

    // One import or re-export of a file, as written, for the walk after the expansion.
    struct ImportRef {
        tessera::compiler::jsx::ItemKind kind;
        std::string source;
        bool side_effect;
        bool css_module;
    };

    // A project file parsed and expanded only so another file can import its stores (#1121).
    struct Declaring {
        tessera::compiler::jsx::ModuleParseResult parsed;
        std::unique_ptr<tessera::compiler::jsx::SourceMap> map;
        std::unique_ptr<tessera::compiler::jsx::DiagnosticSink> sink;
    };

    // The declaring module of the project file `target`, parsed and expanded once. Its expansion
    // is what records the file's `StoreDecl`s; its diagnostics are not reported from here (the walk
    // reports them when it visits the file as a unit), and a file that does not parse binds
    // nothing. It is separate from the unit on purpose: the units keep the walk's pre-order, which
    // the order of the stylesheets (and so the cascade) follows, while a declaration must be
    // expanded BEFORE its importer, so the two cannot be one walk.
    const Declaring* declaring_of(const ProjectFile& target,
                                  std::set<std::string>* chain = nullptr) {
        namespace jsx = tessera::compiler::jsx;
        const std::string key = normalize_project_path(target.path);
        if (const auto known = declaring_.find(key); known != declaring_.end()) {
            return known->second.get();
        }
        auto declaring = std::make_unique<Declaring>();
        declaring->parsed = jsx::parse_module(target.text);
        if (declaring->parsed.root != nullptr && !declaring->parsed.has_errors()) {
            declaring->map = std::make_unique<jsx::SourceMap>(target.text);
            declaring->sink = std::make_unique<jsx::DiagnosticSink>(*declaring->map, jsx::Limits{});
            jsx::FrontEndOptions options;
            options.catalog_keys = catalog_keys_ ? &*catalog_keys_ : nullptr;
            // A helper module may call another one's helpers (ADR-128), so its own imports are
            // bound first. A file already on the chain is a cycle, which the lowering reports.
            std::set<std::string> own;
            std::set<std::string>& binding = chain != nullptr ? *chain : own;
            binding.insert(key);
            bind_helper_imports(*declaring->parsed.root, key, binding);
            binding.erase(key);
            (void)jsx::expand_custom_hooks(*declaring->parsed.root, *declaring->map, options,
                                           *declaring->sink);
        }
        return declaring_.emplace(key, std::move(declaring)).first->second.get();
    }

    // #1121: a store declared in another file is bound before this file's expansion rewrites its
    // hook calls: `import_stores` records the declaring module's stores under the import's local
    // names, in import order, as the driver's `finish_one` does. The importer is not told about
    // a target that is missing or does not parse; the import loop in `visit` and the walk of that
    // file report those. A cycle needs no guard here: a declaring module is expanded on its own and
    // binds nothing itself.
    void bind_store_imports(WalkUnit& unit, const std::string& path) {
        namespace jsx = tessera::compiler::jsx;
        for (const jsx::ModuleItem& item : unit.parsed.root->items) {
            if (item.kind != jsx::ItemKind::Import || item.side_effect ||
                !item.css_module_binding.empty() || item.source.empty() ||
                !is_relative(item.source)) {
                continue;
            }
            const std::string key =
                tessera::compiler::lowering::join_project_path(directory_of(path), item.source);
            const ProjectFile* target = find_import_target(input_.sources, key);
            if (target == nullptr || normalize_project_path(target->path) == path) {
                continue;
            }
            const Declaring* declaring = declaring_of(*target);
            if (declaring->parsed.root != nullptr && declaring->map != nullptr) {
                jsx::import_stores(*unit.parsed.root, *declaring->parsed.root, item.source);
                jsx::import_outlet_types(*unit.parsed.root, *declaring->parsed.root, item.source);
                jsx::import_contexts(*unit.parsed.root, *declaring->parsed.root, item.source);
            }
        }
    }

    // ADR-128: binds the pure helpers the project files `module` imports declare, before its own
    // expansion inlines them. `chain` holds the files being bound, so a cycle ends.
    void bind_helper_imports(tessera::compiler::jsx::Module& module, const std::string& path,
                             std::set<std::string>& chain) {
        namespace jsx = tessera::compiler::jsx;
        for (const jsx::ModuleItem& item : module.items) {
            if (item.kind != jsx::ItemKind::Import || item.side_effect || item.type_only ||
                !item.css_module_binding.empty() || item.source.empty() ||
                chain.size() > detail::kMaxHelperImportChain) {
                continue;
            }
            const std::string key = is_relative(item.source)
                                        ? tessera::compiler::lowering::join_project_path(
                                              directory_of(path), item.source)
                                        : package_key(item.source);
            const ProjectFile* target =
                key.empty() ? nullptr : find_import_target(input_.sources, key);
            if (target == nullptr || chain.contains(normalize_project_path(target->path))) {
                continue;
            }
            const Declaring* declaring = declaring_of(*target, &chain);
            if (declaring->parsed.root != nullptr && declaring->map != nullptr) {
                jsx::import_helpers(module, *declaring->parsed.root, item.source);
            }
        }
    }

    bool add_sheet(const std::string& key, const std::string& importer) {
        for (const SheetUse& known : sheets_) {
            if (known.path == key) {
                return true;
            }
        }
        const ProjectFile* sheet = find_file(input_.stylesheets, key);
        if (sheet == nullptr) {
            fail(WalkFailure::Kind::Stylesheet, importer,
                 importer + ": the stylesheet `" + key + "` is not in the project");
            return false;
        }
        sheets_.push_back(SheetUse{key, std::string(sheet->text)});
        return true;
    }

    const ProjectInput& input_;
    // Declared before `units_`: each unit's analysis points into it, so it is destroyed last.
    std::optional<tessera::compiler::services::ServicesManifest> services_;
    std::optional<std::set<std::string>> catalog_keys_;
    // Declared before `units_`: a unit's imported stores point into these, so they are destroyed
    // last.
    std::map<std::string, std::unique_ptr<Declaring>> declaring_;
    std::vector<std::unique_ptr<WalkUnit>> units_;
    std::vector<SheetUse> sheets_;
    std::unique_ptr<WalkUnit> failed_;
    std::optional<WalkFailure> failure_;
};

} // namespace tessera::compiler::codegen::cli
