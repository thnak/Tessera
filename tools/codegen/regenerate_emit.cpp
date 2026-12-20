// SPDX-License-Identifier: MIT

#include "css_import_resolver.hpp"
#include "emit_library_components.hpp"
#include "regenerate_emit.hpp"
#include "style_coverage.hpp"
#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {

namespace fs = std::filesystem;

namespace {

std::string style_coverage_text(const Options& options, const ProjectIdentity& identity,
                                const ir::IrModule& module,
                                std::span<const StylesheetSource> stylesheets) {
    std::vector<ui::style::PreparedStyleSheet> prepared;
    prepared.reserve(stylesheets.size() + options.coverage_css_paths.size());
    for (const StylesheetSource& sheet : stylesheets) {
        // Coverage reads what the blob holds, so a sheet's `@import`s are inlined here too.
        CssImportResolver imports(identity);
        prepared.push_back(ui::style::prepare_stylesheet(
            sheet.blob_text, ui::style::PropertyRegistry{}, imports.options_for(sheet.on_disk)));
    }
    for (const std::string& path : options.coverage_css_paths) {
        std::ifstream in(path, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)),
                               std::istreambuf_iterator<char>());
        prepared.push_back(ui::style::prepare_stylesheet(text));
    }
    return format_style_coverage(analyze_style_coverage(module, prepared));
}

} // namespace

void emit_single_output(const Options& options, const ProjectIdentity& identity,
                        const ir::IrModule& module, std::span<const StylesheetSource> stylesheets,
                        Outcome& outcome) {
    const std::string& target_path =
        !options.emit_library_cpp_path.empty() ? options.emit_library_cpp_path
        : !options.style_coverage_path.empty() ? options.style_coverage_path
                                               : options.emit_ir_path;
    const fs::path target(target_path);
    if (target.has_parent_path()) {
        std::error_code directory_error;
        fs::create_directories(target.parent_path(), directory_error);
        if (directory_error) {
            report(outcome, true,
                   "tessera_codegen: cannot create `" + target.parent_path().string() +
                       "`: " + directory_error.message());
            outcome.exit_code = 2;
            return;
        }
    }
    if (!options.emit_ir_path.empty() || !options.style_coverage_path.empty()) {
        const std::string text = !options.emit_ir_path.empty()
                                     ? ir::write_ir_json(module)
                                     : style_coverage_text(options, identity, module, stylesheets);
        if (tessera::detail::write_if_changed(target, text) ==
            tessera::detail::WriteResult::Failed) {
            report(outcome, true, "tessera_codegen: cannot write `" + target.string() + "`");
            outcome.exit_code = 2;
            return;
        }
    } else if (std::string why; !emit_library_components_cpp(
                   module, target.string(), why,
                   LibraryIdentity{options.library_package, options.library_package_version})) {
        report(outcome, true, "tessera_codegen: " + why);
        outcome.exit_code = 1;
        return;
    }
    if (options.verbose) {
        report(outcome, false, target.string() + ": written");
    }
}

} // namespace tessera::compiler::codegen::cli::internal
