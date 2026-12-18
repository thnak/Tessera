// SPDX-License-Identifier: MIT
//
// The public overload set of module lowering. The work is `internal::lower_files`
// (module_lowering.cpp); the overloads only fix its optional arguments. Split out of
// module_lowering.cpp, which is at its size budget.

#include "node_lowering_internal.hpp"
#include "tessera/compiler/ir/optimize/pipeline.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"

#include <span>
#include <string_view>

namespace tessera::compiler::lowering {

ModuleLoweringResult lower_module(const ModuleSource& source, std::string_view module_name) {
    return internal::lower_files(std::span<const ModuleSource>(&source, 1), module_name, {}, {},
                                 ir::optimize::PipelineConfig{}, nullptr);
}

ModuleLoweringResult lower_project(std::span<const ModuleSource> files,
                                   std::string_view module_name) {
    return internal::lower_files(files, module_name, {}, {}, ir::optimize::PipelineConfig{},
                                 nullptr);
}

ModuleLoweringResult lower_project(std::span<const ModuleSource> files,
                                   std::string_view module_name,
                                   std::span<const PackageRoot> packages) {
    return internal::lower_files(files, module_name, packages, {}, ir::optimize::PipelineConfig{},
                                 nullptr);
}

ModuleLoweringResult lower_project(std::span<const ModuleSource> files,
                                   std::string_view module_name,
                                   std::span<const PackageRoot> packages,
                                   std::span<const StylesheetFile> stylesheets) {
    return internal::lower_files(files, module_name, packages, stylesheets,
                                 ir::optimize::PipelineConfig{}, nullptr);
}

ModuleLoweringResult lower_project(std::span<const ModuleSource> files,
                                   std::string_view module_name,
                                   std::span<const PackageRoot> packages,
                                   std::span<const StylesheetFile> stylesheets,
                                   const ir::optimize::PipelineConfig& optimize,
                                   ir::optimize::PipelineReport* optimize_report) {
    return internal::lower_files(files, module_name, packages, stylesheets, optimize,
                                 optimize_report);
}

ModuleLoweringResult lower_project(std::span<const ModuleSource> files,
                                   std::string_view module_name,
                                   std::span<const PackageRoot> packages,
                                   std::span<const StylesheetFile> stylesheets,
                                   std::span<const CustomElementSpec> custom_elements) {
    return internal::lower_files(files, module_name, packages, stylesheets,
                                 ir::optimize::PipelineConfig{}, nullptr, custom_elements);
}

ModuleLoweringResult lower_project(std::span<const ModuleSource> files,
                                   std::string_view module_name,
                                   std::span<const PackageRoot> packages,
                                   std::span<const StylesheetFile> stylesheets,
                                   std::span<const CustomElementSpec> custom_elements,
                                   const ir::optimize::PipelineConfig& optimize,
                                   ir::optimize::PipelineReport* optimize_report) {
    return internal::lower_files(files, module_name, packages, stylesheets, optimize,
                                 optimize_report, custom_elements);
}

} // namespace tessera::compiler::lowering
