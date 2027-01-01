// SPDX-License-Identifier: MIT

#include "component_shadowing.hpp"
#include "module_css.hpp"

#include <algorithm>
#include <array>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kLibraryPackage = "tessera-ui";
constexpr std::string_view kRenamePrefix = "TesseraUi";

// The form machinery: lowering and codegen find these by name (`comp::Field` synthesis, `<form>`
// bindings), so they are not renamed and keep the earlier rules.
constexpr std::array<std::string_view, 6> kFixedNames{"Field",      "FieldArray",  "FieldArrayRow",
                                                      "FieldLabel", "FieldStatus", "Form"};

bool under(std::string_view file, std::string_view root) {
    return file.size() > root.size() && file.starts_with(root) && file[root.size()] == '/';
}

} // namespace

std::optional<DuplicateComponent>
find_duplicate_component(std::span<const std::span<const std::string>> declared_names) {
    for (std::size_t i = 0; i < declared_names.size(); ++i) {
        for (std::size_t j = i + 1; j < declared_names.size(); ++j) {
            for (const std::string& name : declared_names[i]) {
                if (std::find(declared_names[j].begin(), declared_names[j].end(), name) !=
                    declared_names[j].end()) {
                    return DuplicateComponent{i, name};
                }
            }
        }
    }
    return std::nullopt;
}

std::string_view library_base_name(std::string_view name) {
    if (name.size() > kRenamePrefix.size() && name.starts_with(kRenamePrefix)) {
        name.remove_prefix(kRenamePrefix.size());
    }
    return name;
}

ComponentShadowing::ComponentShadowing(std::span<const ModuleSource> sources,
                                       std::span<const PackageRoot> packages)
    : library_files_(sources.size(), false) {
    for (std::size_t i = 0; i < sources.size(); ++i) {
        for (const PackageRoot& package : packages) {
            if (package.name == kLibraryPackage && under(sources[i].file, package.root)) {
                library_files_[i] = true;
            }
        }
        if (library_files_[i] || sources[i].module == nullptr) {
            continue;
        }
        for (const jsx::ModuleItem& item : sources[i].module->items) {
            if (item.kind == jsx::ItemKind::Component &&
                std::find(kFixedNames.begin(), kFixedNames.end(), item.name) == kFixedNames.end()) {
                app_.push_back(AppComponent{item.name, &sources[i], item.span});
            }
        }
    }
}

const ComponentShadowing::AppComponent* ComponentShadowing::find(std::string_view name) const {
    const auto found =
        std::find_if(app_.begin(), app_.end(),
                     [name](const AppComponent& component) { return component.name == name; });
    return found == app_.end() ? nullptr : &*found;
}

std::string ComponentShadowing::file_name(std::size_t file, std::string_view declared) const {
    return file < library_files_.size() && library_files_[file] ? library_name(declared)
                                                                : std::string(declared);
}

std::string ComponentShadowing::library_name(std::string_view name) const {
    if (find(name) == nullptr) {
        return std::string(name);
    }
    return std::string(kRenamePrefix) + std::string(name);
}

void ComponentShadowing::rename(std::size_t file, ir::Component& component,
                                std::vector<ir::Binding>& bindings) const {
    component.name = file_name(file, component.name);
    component.id = "comp::" + component.name;
    for (ir::Binding& binding : bindings) {
        binding.component = component.id;
    }
}

void ComponentShadowing::report(std::span<const ir::Component> components,
                                std::vector<LoweringWarning>& warnings) const {
    for (const ir::Component& component : components) {
        const std::string_view base = library_base_name(component.name);
        const AppComponent* app = base == component.name ? nullptr : find(base);
        if (app == nullptr) {
            continue;
        }
        const std::string name(base);
        warnings.push_back(LoweringWarning{
            std::string(app->source->file),
            make_diagnostic(
                *app->source, jsx::Severity::Warning, "TESSERA_COMPONENT_SHADOWS_LIBRARY",
                "component `" + name +
                    "` has the name of a `tessera-ui` component: "
                    "`" +
                    name + "` is this one, and the library's compiles as `" + component.name + "`",
                app->span)});
    }
}

} // namespace tessera::compiler::lowering::internal
