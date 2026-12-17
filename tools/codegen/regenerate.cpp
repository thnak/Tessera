// SPDX-License-Identifier: MIT

// Codegen CLI driver: read .tsx -> parse/analyse -> lower -> validate IR -> generate C++ -> rewrite
// what changed (docs/guides/developer-workflow.md). There is one codegen path (ADR-040): the
// generated `<Component>.g.hpp` base is rewritten wholesale and the developer
// `<Component>.hpp/.cpp` files are scaffolded once and never edited.

#include "add_on_merge.hpp"
#include "diagnostic_record.hpp"
#include "emit_library_components.hpp"
#include "inline_style_resolver.hpp"
#include "package_manifest.hpp"
#include "project_identity.hpp"
#include "regenerate.hpp"
#include "regenerate_assets.hpp"
#include "regenerate_catalog.hpp"
#include "regenerate_developer.hpp"
#include "regenerate_emit.hpp"
#include "regenerate_images.hpp"
#include "regenerate_inputs.hpp"
#include "regenerate_locales.hpp"
#include "regenerate_optimize.hpp"
#include "regenerate_source_file.hpp"
#include "regenerate_stylesheets.hpp"
#include "regenerate_text.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ids/manifest.hpp"
#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/cost_warnings.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/lowering/numeric_warnings.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/compiler/services/manifest.hpp"
#include "tessera/compiler/services/typings.hpp"
#include "tessera/harness/json_parse.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace tessera::compiler::codegen::cli {

using internal::build_stylesheet_embeds;
using internal::build_theme_embed;
using internal::import_target;
using internal::PackageRootSpec;
using internal::ProjectIdentity;
using internal::read_file;
using internal::report;
using internal::resolve_identity;
using internal::ThemePinSpec;

namespace {

namespace fs = std::filesystem;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;
namespace services = tessera::compiler::services;
using detail::derive_module_name;
using detail::diagnostic_text;
using detail::handle_developer_files;
using detail::ir_diagnostic_text;
using detail::safe_file_name;
using detail::SourceFile;

// Reports a front-end, rules or lowering diagnostic: the printed text is unchanged, and the record
// carries the code and span the pipeline already had (docs/specs/compiler-diagnostics-v1.md).
void report_diagnostic(Outcome& outcome, std::string_view path, const jsx::Diagnostic& diagnostic) {
    report(outcome, diagnostic.severity == jsx::Severity::Error, diagnostic_text(path, diagnostic),
           to_record(diagnostic, path));
}

bool generate_files(const ir::IrModule& module, std::span<const StylesheetEmbed> embeds,
                    const std::optional<EmbeddedTheme>& theme, const Options& options,
                    std::vector<GeneratedFile>& files, Outcome& outcome, std::string_view input) {
    const auto generated = generate_typed(module, embeds, theme, options.line_directives);
    if (!generated) {
        const CodegenErrors& errors = generated.error();
        report(outcome, true,
               std::string(input) + ": " +
                   (errors.empty() ? std::string("codegen failed") : errors.front()));
        outcome.exit_code = 1;
        return false;
    }
    files = *generated;
    for (const std::string& warning : codegen_warnings(module, embeds)) {
        report(outcome, false, std::string(input) + ": warning: " + warning);
    }
    return true;
}

} // namespace

namespace {
// The body of run(), split out so the `--diagnostics-json` document is written on every exit path
// (success, a diagnostic, a setup failure) without repeating the write at each return.
Outcome run_impl(const Options& options) {
    Outcome outcome;
    if (!options.import_i18next_path.empty()) {
        internal::run_import_i18next(options, outcome);
        return outcome;
    }
    if (options.inputs.empty()) {
        report(outcome, true, "tessera_codegen: no input .tsx file");
        outcome.exit_code = 2;
        return outcome;
    }
    const int output_modes =
        (!options.emit_ir_path.empty() ? 1 : 0) + (!options.emit_library_cpp_path.empty() ? 1 : 0) +
        (!options.diagnostics_json_path.empty() ? 1 : 0) + (options.query ? 1 : 0) +
        (!options.style_coverage_path.empty() ? 1 : 0);
    if (output_modes > 1) {
        report(outcome, true,
               "tessera_codegen: choose one of --emit-ir, --emit-library-cpp, "
               "--style-coverage and --diagnostics-json");
        outcome.exit_code = 2;
        return outcome;
    }
    const bool emits = !options.emit_ir_path.empty() || !options.emit_library_cpp_path.empty() ||
                       !options.style_coverage_path.empty();
    // `--diagnostics-json` needs no --out: it is another "write one file, generate no C++" mode.
    const bool diagnostics_only = !options.diagnostics_json_path.empty() || options.query;
    if (!emits && !diagnostics_only && options.output_dir.empty()) {
        report(outcome, true, "tessera_codegen: --out is required");
        outcome.exit_code = 2;
        return outcome;
    }

    if (!internal::optimize_flags_ok(options, outcome)) {
        return outcome;
    }
    const std::optional<ProjectIdentity> identity = resolve_identity(options, outcome);
    if (!identity) {
        return outcome;
    }
    if (!check_package_versions(*identity, outcome)) {
        return outcome;
    }
    std::optional<EmbeddedTheme> theme;
    if (!build_theme_embed(*identity, outcome, theme)) {
        return outcome;
    }

    // ADR-050 section 3.1 item 1 (issue #177): `ui/services.json` plus the services and elements
    // of the add-ons (ADR-082). Without a service entry `useService<T>()` has no interface to
    // resolve `T` against and is rejected.
    internal::ProjectContributions contributions;
    if (!internal::load_project_contributions(*identity, outcome, contributions)) {
        return outcome;
    }
    const services::ServicesManifest* const services_ptr =
        contributions.services ? &*contributions.services : nullptr;
    // The default-locale catalog: `--catalog`, else the tessera.json location (#1108).
    internal::CatalogInput catalog;
    if (!internal::load_catalog_input(options, *identity, outcome, catalog)) {
        return outcome;
    }
    // `--extract-catalog` on a project with no catalog file yet starts from an empty one, so the
    // defaults of its first `t("key", "Default")` calls have a catalog to be missing from.
    if (options.extract_catalog && !catalog.loaded) {
        catalog.loaded = true;
        catalog.file = options.catalog_path.empty()
                           ? identity->catalog_dir + "/" + identity->default_locale + ".json"
                           : options.catalog_path;
    }
    jsx::FrontEndOptions front_end;
    front_end.defaulted_catalog_keys = options.extract_catalog ? &catalog.defaulted : nullptr;
    front_end.catalog_keys = catalog.loaded ? &catalog.keys : nullptr;
    front_end.used_catalog_keys = catalog.loaded ? &catalog.used : nullptr;
    // Project-relative names are required with a salt (they feed the ids) and with package roots
    // (bare specifiers match against them); either way the form is POSIX and checkout-independent.
    const bool project_paths = !identity->salt.empty() || !identity->packages.empty();
    std::vector<std::unique_ptr<SourceFile>> sources =
        internal::load_source_files(options, *identity, front_end, services_ptr, outcome);
    if (sources.empty() && outcome.exit_code != 0) {
        return outcome;
    }
    detail::finish_sources(sources, *identity, front_end, services_ptr);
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
            return outcome;
        }
        // Shim and hook expansion diagnostics come first, as in diagnose.cpp: a rejected `t("key")`
        // stays in place and the rules would only call it impure. A warning (a `<picture>` source
        // dropped as undecodable, #1299 decision 2) is reported and the run continues; only an
        // error stops it.
        if (source->expansion_sink != nullptr && !source->expansion_sink->diagnostics().empty()) {
            const bool error = source->expansion_sink->has_errors();
            report_diagnostic(outcome, source->path, source->expansion_sink->diagnostics().front());
            if (error) {
                outcome.exit_code = 1;
                return outcome;
            }
        }
        if (source->analyzed.has_errors()) {
            if (!source->analyzed.diagnostics.empty()) {
                report_diagnostic(outcome, source->path, source->analyzed.diagnostics.front());
            } else {
                report(outcome, true, source->path + ": analysis failed");
            }
            outcome.exit_code = 1;
            return outcome;
        }
    }

    std::vector<lowering::ModuleSource> module_sources;
    module_sources.reserve(sources.size());
    for (const auto& source : sources) {
        module_sources.push_back(source->module_source());
    }
    const std::string module_name = options.module_name.empty()
                                        ? derive_module_name(options.inputs.front())
                                        : options.module_name;
    // The package-root strings live in `identity`, so these views stay valid for the lowering call.
    std::vector<lowering::PackageRoot> packages;
    packages.reserve(identity->packages.size());
    for (const PackageRootSpec& spec : identity->packages) {
        packages.push_back(lowering::PackageRoot{spec.name, spec.root});
    }
    // Stylesheets of the module's CSS imports (issues #80, #463): read here, hashed by lowering.
    // A `*.module.css` contributes its scoped rewrite to the blob and its own bytes to the hash, so
    // the page's scoped `className` values and the blob's selectors agree.
    std::vector<internal::StylesheetSource> stylesheets;
    if (!internal::collect_stylesheets(sources, options, *identity, project_paths, stylesheets,
                                       outcome)) {
        return outcome;
    }
    std::optional<std::vector<StylesheetEmbed>> embeds =
        build_stylesheet_embeds(stylesheets, *identity, outcome);
    if (!embeds) {
        return outcome;
    }
    if (!options.embed_blobs) {
        // ADR-120: production embeds the constexpr tables; the blob is for design time.
        for (StylesheetEmbed& embed : *embeds) {
            embed.bytes.clear();
        }
    }
    const auto stylesheet_files = internal::lowering_stylesheets(stylesheets);
    ir::optimize::PipelineReport optimized;
    lowering::ModuleLoweringResult lowered = lowering::lower_project(
        std::span<const lowering::ModuleSource>(module_sources), module_name, packages,
        stylesheet_files, internal::pipeline_config(*identity, options), &optimized);
    if (!lowered) {
        const lowering::NodeLoweringErrors& errors = lowered.error();
        if (errors.empty()) {
            report(outcome, true, "lowering failed");
        } else {
            // The lowering names the project file a diagnostic belongs to; the entry's path is only
            // the fallback for the few errors that are about the whole project (#1223).
            const jsx::Diagnostic& first = errors.front();
            report_diagnostic(outcome, first.file.empty() ? sources.front()->path : first.file,
                              first);
        }
        outcome.exit_code = 1;
        return outcome;
    }

    lowering::LoweredModule lowered_module = std::move(*lowered);
    // Issue #463: a finding that is not an error (an unread CSS-module class) still has to reach
    // the author, so lowering's warning channel is printed the same way codegen's is.
    for (const lowering::LoweringWarning& warning : lowered_module.warnings) {
        report_diagnostic(outcome, warning.file, warning.diagnostic);
    }
    internal::report_optimize(options, optimized, outcome);
    // Issue #1392: the cost warnings, with the limits of `ui.cost` in tessera.json.
    static_assert(internal::kDefaultCostRecordBytes == lowering::CostLimits{}.record_bytes &&
                  internal::kDefaultCostRecordFields == lowering::CostLimits{}.record_fields);
    const lowering::CostLimits cost_limits{identity->cost_record_bytes,
                                           identity->cost_record_fields};
    for (const lowering::LoweringWarning& warning :
         lowering::cost_warnings(lowered_module, cost_limits)) {
        report_diagnostic(outcome, warning.file, warning.diagnostic);
    }
    // Issue #1887 slice 5: numeric warnings (sign mixes, narrowing, unsigned wrap, float compares).
    for (const lowering::LoweringWarning& warning : lowering::numeric_warnings(lowered_module)) {
        report_diagnostic(outcome, warning.file, warning.diagnostic);
    }
    internal::report_unused_catalog_keys(options, catalog, outcome);
    internal::report_translation_gaps(options, *identity, catalog, outcome);
    internal::extract_defaulted_keys(options, *identity, catalog, outcome);
    if (outcome.exit_code != 0) {
        return outcome;
    }
    ir::IrModule module;
    module.name = lowered_module.name;
    module.components = std::move(lowered_module.components);
    module.bindings = std::move(lowered_module.bindings);
    module.stylesheets = std::move(lowered_module.stylesheets);
    module.types = std::move(lowered_module.types);
    module.stores = std::move(lowered_module.stores);

    if (!options.emit_library_cpp_path.empty()) {
        // The build-time library registry has no project: its ids come from the fixed library salt
        // so inserting a library component cannot shift the ids of the others
        // (docs/specs/automation-ids-v1.md section 2.1).
        const auto assigned = tessera::compiler::ids::assign_library_identity(module);
        if (!assigned) {
            report(outcome, true, "tessera_codegen: " + assigned.error().message);
            outcome.exit_code = 1;
            return outcome;
        }
    } else if (!identity->salt.empty()) {
        const auto assigned = tessera::compiler::ids::assign_identity(module, identity->salt);
        if (!assigned) {
            report(outcome, true, "tessera_codegen: " + assigned.error().message);
            outcome.exit_code = 1;
            return outcome;
        }
    }

    // Without a salt nothing computes componentId/uiId/automationId; the validator reports them as
    // missing. They are the only documented diagnostics the CLI filters (docs/guides/
    // developer-workflow.md), and every other IR diagnostic still fails the run.
    const std::vector<ir::IrDiagnostic> all_diagnostics = ir::validate(module);
    const bool identity_assigned =
        !identity->salt.empty() || !options.emit_library_cpp_path.empty();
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
        return outcome;
    }

    // `--diagnostics-json` is a pure query: it reports what the front end, the analysis, the
    // lowering and the validator found and writes no C++, so a clean input produces an empty
    // `diagnostics` array and exit 0 (docs/specs/compiler-diagnostics-v1.md section 3). No
    // "written" message is reported here: the document holds diagnostics, not progress notes.
    if (diagnostics_only) {
        if (options.capture_ir) {
            outcome.ir_json = ir::write_ir_json(module);
        }
        return outcome;
    }

    // Build-time emission modes. Each writes exactly one file and generates no per-component C++;
    // the TSX sources are the single source of truth, so a source that does not lower cleanly
    // stops the run here (the build fails rather than falling back to hand-built data).
    if (emits) {
        internal::emit_single_output(options, *identity, module, stylesheets, outcome);
        return outcome;
    }

    std::vector<GeneratedFile> files;
    if (!generate_files(module, *embeds, theme, options, files, outcome, options.inputs.front())) {
        return outcome;
    }

    if (services_ptr != nullptr) {
        // The editor typings for the services TSX may name (spec section 3 item 4); generated,
        // covered by --check.
        files.push_back({"services.d.ts", services::write_services_typings(*services_ptr)});
    }
    if (!contributions.elements.empty()) {
        files.push_back(
            {"elements.d.ts", internal::write_elements_typings(contributions.elements)});
    }
    for (GeneratedFile& file : internal::add_on_files(module.name, contributions.resources)) {
        files.push_back(std::move(file));
    }

    // The project image bundle (#1299); a project with no matching images emits no file.
    if (!internal::add_image_file(module.name, *identity, files, outcome)) {
        return outcome;
    }

    // The supported-locale table (#1234); no `i18n` object emits no file, as before.
    internal::add_locales_file(module.name, *identity, files);

    if (!identity->salt.empty()) {
        // The manifest resolves the numeric ids to names and sources; it is generated, covered by
        // --check, and has no protected regions.
        files.push_back({"automation.manifest.json",
                         tessera::compiler::ids::write_manifest(module, identity->salt)});
    }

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
        return outcome;
    }

    bool drift = false;
    for (const GeneratedFile& file : files) {
        if (!safe_file_name(file.path)) {
            report(outcome, true,
                   "tessera_codegen: refusing an unsafe generated path `" + file.path + "`");
            outcome.exit_code = 2;
            return outcome;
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
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        if (!out) {
            report(outcome, true, "tessera_codegen: cannot write `" + target.string() + "`");
            outcome.exit_code = 2;
            return outcome;
        }
        out << content;
        if (options.verbose) {
            report(outcome, false, target.string() + ": written");
        }
    }
    if (outcome.exit_code == 0) {
        const fs::path developer_dir =
            options.dev_dir.empty() ? output_dir : fs::path(options.dev_dir);
        std::error_code dev_error;
        if (!options.dev_dir.empty() && !options.check_only && !options.dry_run) {
            fs::create_directories(developer_dir, dev_error);
        }
        std::vector<std::string> package_roots;
        for (const PackageRootSpec& spec : identity->packages) {
            package_roots.push_back(spec.root);
        }
        handle_developer_files(module, output_dir, developer_dir, package_roots,
                               options.check_only || options.dry_run, options.verbose, outcome);
    }
    if (drift) {
        outcome.exit_code = 1;
    }
    return outcome;
}

} // namespace

std::vector<DiagnosticRecord> diagnostic_records(const Outcome& outcome) {
    // Every message of the run, in report order, becomes one record. `Message::record` was filled
    // where a real diagnostic was in hand; the rest (setup, usage, drift, developer-file warnings)
    // carry their text and severity only, with no invented span.
    std::vector<DiagnosticRecord> records;
    records.reserve(outcome.messages.size());
    for (const Message& message : outcome.messages) {
        DiagnosticRecord record = message.record;
        if (record.message.empty()) {
            record.message = message.text;
        }
        record.severity = message.is_remark ? "remark" : message.is_error ? "error" : "warning";
        records.push_back(std::move(record));
    }
    return records;
}

std::string diagnostics_document(const Options& options, const Outcome& outcome) {
    const std::string primary_file =
        options.inputs.empty() ? std::string() : options.inputs.front();
    return write_diagnostics_json(primary_file, diagnostic_records(outcome));
}

namespace {

// #1224: the paths of the generated files, so a build rule can list them as outputs. Sorted, one
// per line, with the output directory in front; a failed run lists nothing.
void write_output_list(const Options& options, Outcome& outcome) {
    std::vector<std::string> paths;
    for (const GeneratedEntry& entry : outcome.generated) {
        paths.push_back((fs::path(options.output_dir) / entry.path).generic_string());
    }
    std::sort(paths.begin(), paths.end());
    std::string text;
    for (const std::string& path : paths) {
        text += path + "\n";
    }
    std::ofstream out(options.list_outputs_path, std::ios::binary | std::ios::trunc);
    out << text;
    if (!out) {
        report(outcome, true, "tessera_codegen: cannot write `" + options.list_outputs_path + "`");
        outcome.exit_code = 2;
    }
}

} // namespace

Outcome run(const Options& options) {
    Options effective = options;
    if (!options.list_outputs_path.empty()) {
        effective.collect_generated = true;
    }
    Outcome outcome = run_impl(effective);
    if (!options.list_outputs_path.empty() && outcome.exit_code == 0) {
        write_output_list(options, outcome);
    }
    if (options.diagnostics_json_path.empty()) {
        return outcome;
    }
    // The document is written even when the run failed, because "why did it fail" is the question
    // the page exists to answer.
    const std::vector<DiagnosticRecord> records = diagnostic_records(outcome);
    const std::string primary_file =
        options.inputs.empty() ? std::string() : options.inputs.front();
    std::string error;
    if (!write_diagnostics_file(options.diagnostics_json_path, primary_file, records, error)) {
        report(outcome, true, "tessera_codegen: " + error);
        outcome.exit_code = 2;
    }
    return outcome;
}

} // namespace tessera::compiler::codegen::cli
