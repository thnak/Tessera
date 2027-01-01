// SPDX-License-Identifier: MIT

#include "library_resolution.hpp"
#include "module_css.hpp"

namespace tessera::compiler::lowering::internal {
namespace {

// The `tessera-ui` package ships bundled with the compiler (its sources are packages/tessera-ui
// and the registry is generated from them). A project that configures its own `tessera-ui` root
// *and stages those sources* compiles them as ordinary files; otherwise the bundled copy answers.
// (Every shipped sample configures `packages/tessera-ui` without carrying the folder, so
// "configured" alone must not shadow the registry; the preview walk chases files under exactly
// this condition, and the two cannot disagree.)
constexpr std::string_view kLibraryPackage = "tessera-ui";

bool has_ref(const LibraryFileEntry& file, std::string_view name) {
    for (const ComponentRef& reference : *file.component_refs) {
        if (reference.name == name) {
            return true;
        }
    }
    return false;
}

bool project_stages_under(const LibraryProjectState& state, std::string_view root) {
    for (const std::string_view file : state.files) {
        if (file.size() > root.size() && file.compare(0, root.size(), root) == 0 &&
            file[root.size()] == '/') {
            return true;
        }
    }
    return false;
}

} // namespace

void library_fail(LibraryProjectState& state, const ModuleSource& source, std::string_view code,
                  std::string message, jsx::Span span) {
    if (!state.error) {
        state.error = make_diagnostic(source, jsx::Severity::Error, code, std::move(message), span);
    }
}

bool is_bundled_library_import(const LibraryProjectState& state, std::string_view specifier,
                               std::span<const PackageRoot> packages) {
    if (specifier != kLibraryPackage &&
        !(specifier.size() > kLibraryPackage.size() && specifier.starts_with(kLibraryPackage) &&
          specifier[kLibraryPackage.size()] == '/')) {
        return false;
    }
    for (const PackageRoot& package : packages) {
        if (package.name == kLibraryPackage && project_stages_under(state, package.root)) {
            return false;
        }
    }
    return true;
}

// `from "tessera-ui"` and `from "tessera-ui/<Name>"` against the bundled registry: every imported
// name must be a library component (and the component named by a subpath), and it becomes an
// ordinary component reference whose IR declaration the module receives.
bool resolve_bundled_library(LibraryProjectState& state, LibraryFileEntry& entry,
                             const jsx::ModuleItem& item, const ComponentShadowing& shadowing) {
    const ModuleSource& source = *entry.source;
    const std::string_view subpath = std::string_view(item.source).substr(kLibraryPackage.size());
    const std::string_view only = subpath.empty() ? std::string_view() : subpath.substr(1);
    if (!only.empty() && find_library_component(only) == nullptr) {
        library_fail(state, source, "TESSERA_IR_UNRESOLVED",
                     "import `" + item.source +
                         "` does not name a component of the `tessera-ui` package",
                     item.span);
        return false;
    }
    for (const jsx::ImportName& name : item.names) {
        if (name.type_only) {
            continue;
        }
        const LibraryComponent* library = find_library_component(name.name);
        if (library == nullptr || (!only.empty() && name.name != only)) {
            library_fail(state, source, "TESSERA_IR_UNRESOLVED",
                         "`" + std::string(name.name) + "` is not exported by `" + item.source +
                             "`",
                         item.span);
            return false;
        }
        if (!has_ref(entry, name.local())) {
            entry.component_refs->push_back(ComponentRef{
                std::string(name.local()), "comp::" + shadowing.library_name(library->name)});
        }
    }
    return true;
}

} // namespace tessera::compiler::lowering::internal
