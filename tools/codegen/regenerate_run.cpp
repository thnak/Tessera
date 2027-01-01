// SPDX-License-Identifier: MIT

#include "diagnostic_record.hpp"
#include "regenerate_developer.hpp"
#include "regenerate_inputs.hpp"
#include "regenerate_run.hpp"
#include "regenerate_text.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ids/manifest.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/detail/write_if_changed.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {

namespace fs = std::filesystem;
using detail::diagnostic_text;
using detail::handle_developer_files;
using detail::ir_diagnostic_text;
using detail::safe_file_name;
using detail::SourceFile;
using detail::write_developer_unit;

void report_diagnostic(Outcome& outcome, std::string_view path, const jsx::Diagnostic& diagnostic) {
    report(outcome, diagnostic.severity == jsx::Severity::Error, diagnostic_text(path, diagnostic),
           to_record(diagnostic, path));
}

bool check_sources(const std::vector<std::unique_ptr<SourceFile>>& sources, Outcome& outcome) {
    for (const auto& source : sources) {
        if (!source->parses()) {
            // A diagnostic wins: a limit check fails without a root, so testing `root == nullptr`
            // first discarded its classified code.
            if (!source->parsed.diagnostics.empty()) {
                report_diagnostic(outcome, source->path, source->parsed.diagnostics.front());
            } else {
                report(outcome, true, source->path + ": the file cannot be parsed");
            }
            outcome.exit_code = 1;
            return false;
        }
        // Shim and hook expansion diagnostics come first, as in diagnose.cpp: a rejected `t("key")`
        // stays in place and the rules would only call it impure. A warning (a `<picture>` source
        // dropped as undecodable, #1299 decision 2) is reported and the run continues; only an
        // error stops it.
        if (source->expansion_sink != nullptr) {
            for (const jsx::Diagnostic& diagnostic : source->expansion_sink->diagnostics()) {
                report_diagnostic(outcome, source->path, diagnostic);
                if (diagnostic.severity == jsx::Severity::Error) {
                    outcome.exit_code = 1;
                    return false;
                }
            }
        }
        // Warnings are reported even when the run continues (issue #1559: `ui.hooks.strict: false`
        // makes a hook outside `ui.hooks.allowed` a warning); the first error stops the file.
        for (const jsx::Diagnostic& diagnostic : source->analyzed.diagnostics) {
            report_diagnostic(outcome, source->path, diagnostic);
            if (diagnostic.severity == jsx::Severity::Error) {
                outcome.exit_code = 1;
                return false;
            }
        }
        if (source->analyzed.has_errors()) {
            report(outcome, true, source->path + ": analysis failed");
            outcome.exit_code = 1;
            return false;
        }
    }
    return true;
}

bool assign_and_validate(ir::IrModule& module, const ProjectIdentity& identity,
                         const Options& options, Outcome& outcome) {
    if (!options.emit_library_cpp_path.empty()) {
        // The build-time library registry has no project: its ids come from the fixed library salt
        // so inserting a library component cannot shift the ids of the others
        // (docs/specs/automation-ids-v1.md section 2.1).
        const auto assigned = tessera::compiler::ids::assign_library_identity(module);
        if (!assigned) {
            report(outcome, true, "tessera_codegen: " + assigned.error().message);
            outcome.exit_code = 1;
            return false;
        }
    } else if (!identity.salt.empty()) {
        const auto assigned = tessera::compiler::ids::assign_identity(module, identity.salt);
        if (!assigned) {
            report(outcome, true, "tessera_codegen: " + assigned.error().message);
            outcome.exit_code = 1;
            return false;
        }
    }

    // Without a salt nothing computes componentId/uiId/automationId; the validator reports them as
    // missing. They are the only documented diagnostics the CLI filters (docs/guides/
    // developer-workflow.md), and every other IR diagnostic still fails the run.
    const std::vector<ir::IrDiagnostic> all_diagnostics = ir::validate(module);
    const bool identity_assigned = !identity.salt.empty() || !options.emit_library_cpp_path.empty();
    const auto deferred_identity = [identity_assigned](const ir::IrDiagnostic& diagnostic) {
        if (identity_assigned || diagnostic.code != "TESSERA_IR_MISSING_ID") {
            return false;
        }
        return diagnostic.message.find("componentId") != std::string::npos ||
               diagnostic.message.find("uiId") != std::string::npos ||
               diagnostic.message.find("automationId") != std::string::npos;
    };
    const auto first_ir = std::find_if(
        all_diagnostics.begin(), all_diagnostics.end(),
        [&](const ir::IrDiagnostic& diagnostic) { return !deferred_identity(diagnostic); });
    if (first_ir != all_diagnostics.end()) {
        report(outcome, true, ir_diagnostic_text(*first_ir), to_record(*first_ir));
        outcome.exit_code = 1;
        return false;
    }
    return true;
}

void write_generated_files(const Options& options, const ProjectIdentity& identity,
                           const ir::IrModule& module, std::span<const GeneratedFile> files,
                           Outcome& outcome) {
    const fs::path output_dir(options.output_dir);
    std::error_code error;
    if (!options.dry_run) {
        fs::create_directories(output_dir, error);
    }
    if (error) {
        report(outcome, true,
               "tessera_codegen: cannot create output directory `" + output_dir.string() +
                   "`: " + error.message());
        outcome.exit_code = 2;
        return;
    }

    bool drift = false;
    for (const GeneratedFile& file : files) {
        if (!safe_file_name(file.path)) {
            report(outcome, true,
                   "tessera_codegen: refusing an unsafe generated path `" + file.path + "`");
            outcome.exit_code = 2;
            return;
        }
        const fs::path target = output_dir / file.path;
        const std::optional<std::string> existing =
            fs::exists(target) ? read_file(target) : std::nullopt;
        std::string content = file.text;
        if (options.dry_run || options.collect_generated) {
            outcome.generated.push_back(GeneratedEntry{file.path, content,
                                                       !existing ? GeneratedStatus::New
                                                       : *existing == content
                                                           ? GeneratedStatus::Unchanged
                                                           : GeneratedStatus::Changed});
        }
        if (options.dry_run) {
            if (!existing || *existing != content) {
                outcome.drift = true;
            }
            continue;
        }
        if (existing) {
            // The generated base and the manifest are rewritten wholesale: they carry no
            // developer-owned content, only the scaffolded `<Component>.hpp/.cpp` does, and those
            // are handled by handle_developer_files() below and never written here.
            if (*existing == content) {
                if (options.verbose) {
                    report(outcome, false, target.string() + ": unchanged");
                }
                continue;
            }
        }
        if (options.check_only) {
            drift = true;
            report(outcome, true, target.string() + ": out of date");
            continue;
        }
        if (tessera::detail::write_if_changed(target, content) ==
            tessera::detail::WriteResult::Failed) {
            report(outcome, true, "tessera_codegen: cannot write `" + target.string() + "`");
            outcome.exit_code = 2;
            return;
        }
        if (options.verbose) {
            report(outcome, false, target.string() + ": written");
        }
    }
    std::vector<std::string> package_roots;
    for (const PackageRootSpec& spec : identity.packages) {
        package_roots.push_back(spec.root);
    }
    if (outcome.exit_code == 0) {
        const fs::path developer_dir =
            options.dev_dir.empty() ? output_dir : fs::path(options.dev_dir);
        std::error_code dev_error;
        if (!options.dev_dir.empty() && !options.check_only && !options.dry_run) {
            fs::create_directories(developer_dir, dev_error);
        }
        handle_developer_files(module, output_dir, developer_dir, package_roots,
                               options.check_only || options.dry_run, options.verbose, outcome);
    }
    if (outcome.exit_code == 0 && !options.amalgamate_path.empty() && !options.check_only &&
        !options.dry_run) {
        // The fixed-name translation unit `tessera_add_app` compiles: a custom command cannot know
        // the import graph at configure time, but it can name this one file as its output. The
        // include list is deterministic (sorted paths relative to the amalgamation file), and the
        // generated base headers compile as part of it just as they do in their own TUs.
        std::vector<std::string> units;
        for (const GeneratedFile& file : files) {
            if (fs::path(file.path).extension() == ".cpp") {
                units.push_back(file.path);
            }
        }
        for (const ir::Component& component : module.components) {
            const std::string name = component.name;
            bool in_output = options.dev_dir.empty();
            if (!in_output) {
                for (const std::string& root : package_roots) {
                    if (component.source.file.rfind(root + "/", 0) == 0) {
                        in_output = true;
                        break;
                    }
                }
            }
            if (in_output && fs::exists(output_dir / (name + ".cpp"))) {
                units.push_back(name + ".cpp");
            }
        }
        std::sort(units.begin(), units.end());
        units.erase(std::unique(units.begin(), units.end()), units.end());
        const fs::path amalgamation(options.amalgamate_path);
        const fs::path amalgamation_dir = amalgamation.parent_path();
        if (!amalgamation_dir.empty()) {
            fs::create_directories(amalgamation_dir, error);
            if (error) {
                report(outcome, true,
                       "tessera_codegen: cannot create `" + amalgamation_dir.string() +
                           "`: " + error.message());
                outcome.exit_code = 2;
                return;
            }
        }
        std::string text =
            "// SPDX-License-Identifier: MIT\n"
            "// Generated by tessera_codegen --amalgamate: the module's generated and scaffolded\n"
            "// translation units in one object. Do not edit; regenerate from the TSX sources.\n";
        for (const std::string& unit : units) {
            const fs::path unit_path = fs::absolute(output_dir / unit);
            fs::path relative =
                amalgamation_dir.empty()
                    ? unit_path
                    : fs::relative(unit_path, fs::absolute(amalgamation_dir), error);
            if (error) {
                relative = unit_path;
                error.clear();
            }
            text += "#include \"" + relative.generic_string() + "\"\n";
        }
        if (tessera::detail::write_if_changed(amalgamation, text) ==
            tessera::detail::WriteResult::Failed) {
            report(outcome, true, "tessera_codegen: cannot write `" + amalgamation.string() + "`");
            outcome.exit_code = 2;
            return;
        }
        if (options.verbose) {
            report(outcome, false, amalgamation.string() + ": written");
        }
    }
    if (outcome.exit_code == 0 && !options.developer_unit_path.empty() && !options.check_only &&
        !options.dry_run) {
        write_developer_unit(module, options.dev_dir, package_roots, options.developer_unit_path,
                             options.compiled_sources_path, outcome);
    }
    if (drift) {
        outcome.exit_code = 1;
    }
    return;
}

} // namespace tessera::compiler::codegen::cli::internal
