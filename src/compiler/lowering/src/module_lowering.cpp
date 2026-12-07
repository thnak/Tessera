// SPDX-License-Identifier: MIT

// Slice 9: module- and project-level lowering (docs/design/jsx-ir-lowering.md section 2 and
// decision 13). Every component declaration of every file is lowered once with the slice 6 to 8
// helpers; a component tag resolves to a component declared in the same file or imported from
// another project file, and becomes a `Component` node naming it (never an inlined subtree). File
// reading stays with the caller.

#include "module_css.hpp"
#include "node_lowering_internal.hpp"
#include "optimize_stage.hpp"
#include "record_internal.hpp"
#include "store_lowering.hpp"
#include "tessera/compiler/lowering/library_components.hpp"
#include "type_scope.hpp"
#include "windowing.hpp"

#include <algorithm>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering {
namespace {

// One input file with its cross-file component references resolved.
struct FileEntry {
    const ModuleSource* source = nullptr;
    std::vector<ComponentRef> component_refs;  // local declarations and imported components
    std::vector<std::size_t> import_targets;   // indices of files this file value-imports from
    std::vector<std::string> declared_names;   // component names declared here
    std::vector<CssModuleBinding> css_modules; // issue #463: `import styles from ...` class maps
    // Names still to resolve (issue #70): named imports and type re-exports, paths resolved here.
    std::vector<internal::ProjectModuleRef> named_imports;
    std::vector<internal::ProjectModuleRef> re_exports;
};

struct ProjectState {
    std::vector<FileEntry> files;
    std::vector<std::size_t> order; // file indices sorted by path, the lowering order
    internal::StylesheetSet css;
    std::optional<jsx::Diagnostic> error;
};

void fail(ProjectState& state, const ModuleSource& source, std::string_view code,
          std::string_view message, jsx::Span span, std::string_view suggestion = {}) {
    if (!state.error) {
        state.error = internal::make_diagnostic(source, jsx::Severity::Error, code,
                                                std::string(message), span, suggestion);
    }
}

void fail(ProjectState& state, jsx::Diagnostic diagnostic) {
    if (!state.error) {
        state.error = std::move(diagnostic);
    }
}

const jsx::ModuleItem* find_declaration(const jsx::Module& module, std::string_view name) {
    for (const jsx::ModuleItem& item : module.items) {
        if ((item.kind == jsx::ItemKind::Component || item.kind == jsx::ItemKind::TypeAlias ||
             item.kind == jsx::ItemKind::Const) &&
            item.name == name) {
            return &item;
        }
    }
    return nullptr;
}

bool has_import_cycle(const std::vector<FileEntry>& files, std::size_t start,
                      std::vector<int>& color) {
    if (color[start] == 1) {
        return true;
    }
    if (color[start] == 2) {
        return false;
    }
    color[start] = 1;
    for (const std::size_t target : files[start].import_targets) {
        if (has_import_cycle(files, target, color)) {
            return true;
        }
    }
    color[start] = 2;
    return false;
}

bool has_ref(const FileEntry& file, std::string_view name) {
    for (const ComponentRef& reference : file.component_refs) {
        if (reference.name == name) {
            return true;
        }
    }
    return false;
}

constexpr std::size_t kNoFile = static_cast<std::size_t>(-1);

// Index of the project file whose path (without its extension) is `key`, or kNoFile.
std::size_t find_project_file(const ProjectState& state, std::string_view key) {
    for (std::size_t candidate = 0; candidate < state.files.size(); ++candidate) {
        if (internal::without_extension(state.files[candidate].source->file) == key) {
            return candidate;
        }
    }
    return kNoFile;
}

// Resolves one CSS import of `source`: a side-effect import records the sheet, and a CSS module
// import (issue #463) also scans its class map into the file's bindings.
bool resolve_stylesheet(ProjectState& state, const ModuleSource& source, FileEntry& entry,
                        const jsx::ModuleItem& item, std::span<const StylesheetFile> stylesheets) {
    std::optional<jsx::Diagnostic> diagnostic =
        state.css.resolve(source, item, stylesheets, entry.css_modules);
    if (!diagnostic) {
        return true;
    }
    fail(state, std::move(*diagnostic));
    return false;
}

// The project file a relative or package specifier names, or nullopt after reporting why it does
// not resolve (ADR-014 package roots, issue #70). Shared by named imports and type re-exports.
std::optional<std::size_t> resolve_project_file(ProjectState& state, const ModuleSource& source,
                                                const jsx::ModuleItem& item,
                                                std::span<const PackageRoot> packages) {
    const bool relative = item.source.rfind("./", 0) == 0 || item.source.rfind("../", 0) == 0;
    std::string target_key;
    if (!relative) {
        // A bare specifier names a configured package root: `pkg/Sub` resolves to `<root>/Sub` and
        // a bare `pkg` to `<root>/index`. Everything after that follows the ordinary cross-file
        // rules, so a package is compiled by the same pipeline.
        const PackageRoot* package = nullptr;
        std::string_view sub;
        for (const PackageRoot& candidate : packages) {
            if (item.source == candidate.name) {
                package = &candidate;
                sub = {};
                break;
            }
            if (item.source.size() > candidate.name.size() &&
                item.source.compare(0, candidate.name.size(), candidate.name) == 0 &&
                item.source[candidate.name.size()] == '/') {
                package = &candidate;
                sub = std::string_view(item.source).substr(candidate.name.size() + 1);
                break;
            }
        }
        if (package == nullptr) {
            fail(state, source, "TESSERA_IR_UNSUPPORTED",
                 "import `" + item.source +
                     "` is neither a project file (`./X`) nor a configured package",
                 item.span, "use a relative import or declare the package in the project config");
            return std::nullopt;
        }
        target_key = sub.empty() ? join_project_path(package->root, "index")
                                 : join_project_path(package->root, sub);
    } else {
        target_key = join_project_path(internal::directory_of(source.file), item.source);
    }
    const std::size_t target = find_project_file(state, target_key);
    if (target == kNoFile) {
        fail(state, source, "TESSERA_IR_UNRESOLVED",
             "import `" + item.source + "` does not name a file of this project", item.span);
        return std::nullopt;
    }
    return target;
}

// The `tessera-ui` package ships bundled with the compiler (its sources are packages/tessera-ui and
// the registry is generated from them). A project that configures its own `tessera-ui` package
// root compiles those sources as ordinary project files instead, so the bundled copy only answers
// when no such entry exists.
constexpr std::string_view kLibraryPackage = "tessera-ui";

bool is_bundled_library_import(std::string_view specifier, std::span<const PackageRoot> packages) {
    const bool names_library =
        specifier == kLibraryPackage ||
        (specifier.size() > kLibraryPackage.size() && specifier.starts_with(kLibraryPackage) &&
         specifier[kLibraryPackage.size()] == '/');
    if (!names_library) {
        return false;
    }
    return std::none_of(packages.begin(), packages.end(),
                        [](const PackageRoot& package) { return package.name == kLibraryPackage; });
}

// `from "tessera-ui"` and `from "tessera-ui/<Name>"` against the bundled registry: every imported
// name must be a library component (and the component named by a subpath), and it becomes an
// ordinary component reference whose IR declaration the module receives.
bool resolve_bundled_library(ProjectState& state, FileEntry& entry, const jsx::ModuleItem& item) {
    const ModuleSource& source = *entry.source;
    const std::string_view subpath = std::string_view(item.source).substr(kLibraryPackage.size());
    const std::string_view only = subpath.empty() ? std::string_view() : subpath.substr(1);
    if (!only.empty() && find_library_component(only) == nullptr) {
        fail(state, source, "TESSERA_IR_UNRESOLVED",
             "import `" + item.source + "` does not name a component of the `tessera-ui` package",
             item.span);
        return false;
    }
    for (const jsx::ImportName& name : item.names) {
        const LibraryComponent* library = find_library_component(name.name);
        if (library == nullptr || (!only.empty() && name.name != only)) {
            fail(state, source, "TESSERA_IR_UNRESOLVED",
                 "`" + std::string(name.name) + "` is not exported by `" + item.source + "`",
                 item.span);
            return false;
        }
        if (!has_ref(entry, name.local())) {
            entry.component_refs.push_back(
                ComponentRef{std::string(name.local()), std::string(library->id), true});
        }
    }
    return true;
}

// Builds the component references and import graph of one file. False after reporting an error.
bool resolve_imports(ProjectState& state, std::size_t index, std::span<const PackageRoot> packages,
                     std::span<const StylesheetFile> stylesheets) {
    FileEntry& entry = state.files[index];
    const ModuleSource& source = *entry.source;
    for (const jsx::ModuleItem& item : source.module->items) {
        if (item.kind == jsx::ItemKind::Component) {
            if (std::find(entry.declared_names.begin(), entry.declared_names.end(), item.name) !=
                entry.declared_names.end()) {
                fail(state, source, "TESSERA_IR_MALFORMED",
                     "component `" + item.name + "` is declared twice in this file", item.span);
                return false;
            }
            entry.declared_names.push_back(item.name);
            entry.component_refs.push_back(ComponentRef{item.name, "comp::" + item.name});
        }
    }
    for (const jsx::ModuleItem& item : source.module->items) {
        if (item.kind == jsx::ItemKind::ReExport) {
            // A type re-export is a type-only edge: it adds no runtime import cycle, and its names
            // are resolved by `build_type_names` after every file has been read.
            if (item.source.empty()) {
                entry.re_exports.push_back(internal::ProjectModuleRef{&item, kNoFile});
                continue;
            }
            if (item.source == "tessera" || item.source == "react") {
                fail(state, source, "TESSERA_IR_UNSUPPORTED",
                     "`export type` cannot re-export from the built-in module `" + item.source +
                         "`",
                     item.span, "re-export the name from a project file instead");
                return false;
            }
            const std::optional<std::size_t> target =
                resolve_project_file(state, source, item, packages);
            if (!target) {
                return false;
            }
            entry.re_exports.push_back(internal::ProjectModuleRef{&item, *target});
            continue;
        }
        // Issue #463: a CSS module default import names a stylesheet and binds its class map, so it
        // is resolved here like a side-effect import (never as a project file).
        if (item.kind == jsx::ItemKind::Import &&
            (item.side_effect || !item.css_module_binding.empty())) {
            if (!resolve_stylesheet(state, source, entry, item, stylesheets)) {
                return false;
            }
            continue;
        }
        if (item.kind != jsx::ItemKind::Import) {
            continue;
        }
        if (item.source == "tessera") {
            // Hooks, intrinsics and types resolve through the schema. Library components do not:
            // they ship in the `tessera-ui` package (issue #234, ADR-047 item 1).
            for (const jsx::ImportName& name : item.names) {
                if (find_library_component(name.name) != nullptr) {
                    fail(state, source, "TESSERA_IR_UNSUPPORTED",
                         "`" + std::string(name.name) +
                             "` is a library component and comes from `tessera-ui`, not `tessera`",
                         item.span,
                         "import { " + std::string(name.name) + " } from \"tessera-ui\"");
                    return false;
                }
            }
            continue;
        }
        if (is_bundled_library_import(item.source, packages)) {
            if (!resolve_bundled_library(state, entry, item)) {
                return false;
            }
            continue;
        }
        if (item.source == "react") {
            continue; // React-compatible names resolve through the intrinsic schema table
        }
        const std::optional<std::size_t> target =
            resolve_project_file(state, source, item, packages);
        if (!target) {
            return false;
        }
        // A type-only import binds no value, so it does not join the runtime import cycle graph.
        if (!item.type_only) {
            entry.import_targets.push_back(*target);
        }
        entry.named_imports.push_back(internal::ProjectModuleRef{&item, *target});
        const jsx::Module& target_module = *state.files[*target].source->module;
        for (const jsx::ImportName& name : item.names) {
            if (has_ref(entry, name.local())) {
                continue; // the same name imported twice; the first wins deterministically
            }
            const jsx::ModuleItem* declaration = find_declaration(target_module, name.name);
            if (declaration != nullptr && declaration->kind == jsx::ItemKind::Component) {
                // A renamed import binds the local tag to the target's component id.
                entry.component_refs.push_back(
                    ComponentRef{std::string(name.local()), "comp::" + name.name, true});
            }
            // A missing name may still be exported by a re-export of the target file: the name
            // resolution of `build_type_names` reports it if it is not, so a re-export chain works.
        }
    }
    return true;
}

std::optional<LoweredModule>
finish(ProjectState& state, std::string_view module_name, const TypeNameTable* types,
       const std::vector<ir::RecordType>* records,
       const std::unordered_map<const jsx::TypeNode*, std::string>* anonymous_records) {
    LoweredModule lower;
    lower.name = std::string(module_name);
    if (records != nullptr) {
        lower.types = *records;
    }
    std::vector<CssModuleUse> css_uses;
    for (const std::size_t index : state.order) {
        const FileEntry& entry = state.files[index];
        const ModuleSource& source = *entry.source;
        for (std::size_t item_index = 0; item_index < source.module->items.size(); ++item_index) {
            const jsx::ModuleItem& item = source.module->items[item_index];
            if (item.kind != jsx::ItemKind::Component) {
                continue;
            }
            const rules::ComponentAnalysis* analysis = source.analysis->find_component(item_index);
            if (analysis == nullptr) {
                fail(state, source, "TESSERA_IR_MALFORMED",
                     "component `" + item.name + "` was not analysed", item.span);
                return std::nullopt;
            }
            const HookLoweringContext context{item,
                                              *analysis,
                                              *source.source_map,
                                              source.file,
                                              entry.component_refs,
                                              source.module,
                                              types,
                                              records,
                                              anonymous_records,
                                              entry.css_modules,
                                              source.analysis};
            LoweredComponentResult component = lower_component(context);
            if (!component) {
                if (!state.error && !component.error().empty()) {
                    state.error = component.error().front();
                    if (state.error->file.empty()) {
                        state.error->file = std::string(source.file);
                    }
                }
                return std::nullopt;
            }
            for (ir::Binding& binding : component->bindings) {
                lower.bindings.push_back(std::move(binding));
            }
            for (CssModuleUse& use : component->css_module_uses) {
                css_uses.push_back(std::move(use));
            }
            lower.components.push_back(std::move(component->component));
        }
    }
    // Issue #463: a class of a module sheet that no component read is a warning. Uses are per
    // component, so collapse them first; the sheets are sorted by path and their classes by name.
    std::sort(css_uses.begin(), css_uses.end(),
              [](const CssModuleUse& left, const CssModuleUse& right) {
                  if (left.path != right.path) {
                      return left.path < right.path;
                  }
                  return left.local < right.local;
              });
    css_uses.erase(std::unique(css_uses.begin(), css_uses.end(),
                               [](const CssModuleUse& left, const CssModuleUse& right) {
                                   return left.path == right.path && left.local == right.local;
                               }),
                   css_uses.end());
    lower.warnings = state.css.unused_classes(css_uses);
    // Library components are IR data, not project files: include each referenced one once. A
    // project component of the same name wins (the local declaration is the reference target), so
    // the built-in declaration is only added when the name is not declared anywhere.
    // The reference's id names the library component; its local tag may be a rename
    // (`import { Field as Row }`), so the lookup is by id, and the declaration keeps its own name.
    std::vector<std::string> referenced_library;
    for (const FileEntry& entry : state.files) {
        for (const ComponentRef& reference : entry.component_refs) {
            const std::span<const LibraryComponent> registry = library_components();
            const auto found =
                std::find_if(registry.begin(), registry.end(),
                             [&](const LibraryComponent& item) { return item.id == reference.id; });
            if (found == registry.end()) {
                continue;
            }
            const std::string name(found->name);
            if (std::find(referenced_library.begin(), referenced_library.end(), name) ==
                referenced_library.end()) {
                referenced_library.push_back(name);
            }
        }
    }
    std::sort(referenced_library.begin(), referenced_library.end());
    for (const std::string& name : referenced_library) {
        const bool declared =
            std::any_of(lower.components.begin(), lower.components.end(),
                        [&](const ir::Component& component) { return component.name == name; });
        if (!declared) {
            lower.components.push_back(make_library_component(*find_library_component(name)));
        }
    }
    lower.stylesheets = state.css.stylesheets;
    std::sort(lower.stylesheets.begin(), lower.stylesheets.end(),
              [](const ir::StylesheetRef& left, const ir::StylesheetRef& right) {
                  return left.path < right.path;
              });
    // ir-v1 section 11: components sorted by source path, then name; bindings sorted by id.
    std::sort(lower.components.begin(), lower.components.end(),
              [](const ir::Component& left, const ir::Component& right) {
                  if (left.source.file != right.source.file) {
                      return left.source.file < right.source.file;
                  }
                  return left.name < right.name;
              });
    std::sort(lower.bindings.begin(), lower.bindings.end(),
              [](const ir::Binding& left, const ir::Binding& right) { return left.id < right.id; });
    return lower;
}

ModuleLoweringResult lower_files(std::span<const ModuleSource> sources,
                                 std::string_view module_name,
                                 std::span<const PackageRoot> packages,
                                 std::span<const StylesheetFile> stylesheets,
                                 const ir::optimize::PipelineConfig& optimize,
                                 ir::optimize::PipelineReport* optimize_report) {
    ProjectState state;
    state.files.resize(sources.size());
    for (std::size_t i = 0; i < sources.size(); ++i) {
        if (sources[i].module == nullptr || sources[i].analysis == nullptr ||
            sources[i].source_map == nullptr) {
            state.error = internal::make_diagnostic(
                sources[i], jsx::Severity::Error, "TESSERA_IR_MALFORMED",
                "a module source needs its module, analysis and map", jsx::Span{});
            return std::unexpected(NodeLoweringErrors{*state.error});
        }
        state.files[i].source = &sources[i];
    }
    for (std::size_t i = 0; i < sources.size(); ++i) {
        for (std::size_t j = i + 1; j < sources.size(); ++j) {
            if (sources[i].file == sources[j].file) {
                state.error = internal::make_diagnostic(
                    sources[i], jsx::Severity::Error, "TESSERA_IR_MALFORMED",
                    "the same file is lowered twice: " + std::string(sources[i].file), jsx::Span{});
                return std::unexpected(NodeLoweringErrors{*state.error});
            }
        }
    }
    // Deterministic lowering order: file path. Diagnostics then do not depend on caller order.
    state.order.resize(sources.size());
    for (std::size_t i = 0; i < sources.size(); ++i) {
        state.order[i] = i;
    }
    std::sort(state.order.begin(), state.order.end(), [&](std::size_t left, std::size_t right) {
        return sources[left].file < sources[right].file;
    });
    for (const std::size_t index : state.order) {
        if (!resolve_imports(state, index, packages, stylesheets)) {
            return std::unexpected(NodeLoweringErrors{*state.error});
        }
    }
    // Issue #463: two module sheets whose 24-bit path hash collides would silently share a scope.
    // The set keeps its sheets sorted by path, so the reported pair is deterministic.
    if (std::optional<jsx::Diagnostic> collision = state.css.check_collisions()) {
        fail(state, std::move(*collision));
        return std::unexpected(NodeLoweringErrors{*state.error});
    }
    // A component name is project-wide unique (design decision 3).
    for (std::size_t i = 0; i < state.files.size(); ++i) {
        for (std::size_t j = i + 1; j < state.files.size(); ++j) {
            for (const std::string& name : state.files[i].declared_names) {
                if (std::find(state.files[j].declared_names.begin(),
                              state.files[j].declared_names.end(),
                              name) != state.files[j].declared_names.end()) {
                    state.error = internal::make_diagnostic(
                        *state.files[i].source, jsx::Severity::Error, "TESSERA_IR_DUPLICATE_ID",
                        "component `" + name + "` is declared in two files", jsx::Span{});
                    return std::unexpected(NodeLoweringErrors{*state.error});
                }
            }
        }
    }
    std::vector<int> color(state.files.size(), 0);
    for (std::size_t i = 0; i < state.files.size(); ++i) {
        if (has_import_cycle(state.files, i, color)) {
            state.error = internal::make_diagnostic(
                *state.files[i].source, jsx::Severity::Error, "TESSERA_IR_UNSUPPORTED",
                "import cycle between project files", jsx::Span{});
            return std::unexpected(NodeLoweringErrors{*state.error});
        }
    }
    // Issue #70: resolve the type names every file imports or re-exports. This needs every file's
    // module paths resolved first, and it must pass before any component is lowered: an imported
    // props alias that cannot be resolved is a diagnostic, never an empty props record.
    std::vector<internal::ProjectFileScope> scopes;
    scopes.reserve(state.files.size());
    for (const FileEntry& file : state.files) {
        scopes.push_back(internal::ProjectFileScope{file.source->file, file.source->module,
                                                    file.source->source_map, file.named_imports,
                                                    file.re_exports});
    }
    internal::ProjectTypeNames types = internal::build_type_names(scopes);
    if (types.error) {
        state.error = std::move(*types.error);
        return std::unexpected(NodeLoweringErrors{*state.error});
    }
    // ADR-051 slice 3: the record type table must exist before any component is lowered, because a
    // prop default or a `useState` initial is lowered against it.
    std::vector<internal::RecordTypeSource> record_sources;
    record_sources.reserve(state.files.size());
    for (const FileEntry& file : state.files) {
        record_sources.push_back(internal::RecordTypeSource{file.source->file, file.source->module,
                                                            file.source->source_map});
    }
    std::expected<internal::CollectedRecords, jsx::Diagnostic> collected =
        internal::collect_record_types(record_sources, types.table);
    if (!collected) {
        state.error = std::move(collected.error());
        return std::unexpected(NodeLoweringErrors{*state.error});
    }
    const std::vector<ir::RecordType>& records = collected->table;
    std::optional<LoweredModule> module =
        finish(state, module_name, &types.table, &records, &collected->anonymous);
    if (!module) {
        return std::unexpected(NodeLoweringErrors{*state.error});
    }
    // ADR-097: the optimize stage. Its first pass is ADR-087 amendment 1, which lists are windowed,
    // and it needs every callee and sheet, so it runs once the whole project is lowered.
    internal::run_optimize_stage(*module, stylesheets, optimize, optimize_report);
    // Issue #1102: the zustand-shim stores of every file, against the record table.
    if (auto error = internal::lower_stores(sources, records, module->stores)) {
        return std::unexpected(NodeLoweringErrors{std::move(*error)});
    }
    return std::move(*module);
}

} // namespace

ModuleLoweringResult lower_module(const ModuleSource& source, std::string_view module_name) {
    return lower_files(std::span<const ModuleSource>(&source, 1), module_name, {}, {},
                       ir::optimize::PipelineConfig{}, nullptr);
}

ModuleLoweringResult lower_project(std::span<const ModuleSource> files,
                                   std::string_view module_name) {
    return lower_files(files, module_name, {}, {}, ir::optimize::PipelineConfig{}, nullptr);
}

ModuleLoweringResult lower_project(std::span<const ModuleSource> files,
                                   std::string_view module_name,
                                   std::span<const PackageRoot> packages) {
    return lower_files(files, module_name, packages, {}, ir::optimize::PipelineConfig{}, nullptr);
}

ModuleLoweringResult lower_project(std::span<const ModuleSource> files,
                                   std::string_view module_name,
                                   std::span<const PackageRoot> packages,
                                   std::span<const StylesheetFile> stylesheets) {
    return lower_files(files, module_name, packages, stylesheets, ir::optimize::PipelineConfig{},
                       nullptr);
}

ModuleLoweringResult lower_project(std::span<const ModuleSource> files,
                                   std::string_view module_name,
                                   std::span<const PackageRoot> packages,
                                   std::span<const StylesheetFile> stylesheets,
                                   const ir::optimize::PipelineConfig& optimize,
                                   ir::optimize::PipelineReport* optimize_report) {
    return lower_files(files, module_name, packages, stylesheets, optimize, optimize_report);
}

} // namespace tessera::compiler::lowering
