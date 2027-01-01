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
#include "regenerate_config.hpp"
#include "regenerate_developer.hpp"
#include "regenerate_emit.hpp"
#include "regenerate_images.hpp"
#include "regenerate_inputs.hpp"
#include "regenerate_locales.hpp"
#include "regenerate_optimize.hpp"
#include "regenerate_run.hpp"
#include "regenerate_source_file.hpp"
#include "regenerate_stylesheets.hpp"
#include "regenerate_text.hpp"
#include "regenerate_used_hooks.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ids/manifest.hpp"
#include "tessera/compiler/image_capabilities.hpp"
#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/cost_warnings.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/lowering/numeric_warnings.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/compiler/services/manifest.hpp"
#include "tessera/compiler/services/typings.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/harness/json_parse.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <set>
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
using detail::SourceFile;
using internal::report_diagnostic;

bool generate_files(const ir::IrModule& module, std::span<const StylesheetEmbed> embeds,
                    const std::optional<EmbeddedTheme>& theme, const Options& options,
                    std::span<const CustomElementSchema> custom_element_schemas,
                    std::vector<GeneratedFile>& files, Outcome& outcome, std::string_view input,
                    std::string_view image_target) {
    const auto generated =
        generate_typed(module, embeds, theme, options.line_directives, image_target,
                       custom_element_schemas, options.data_driven_template);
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
    // Build-time image format filtering is per target platform (#1299 decision 2, #1359). The
    // build targets its host unless --target picks another row of the capability table.
    std::string image_target = options.target;
    if (image_target.empty()) {
#if defined(_WIN32)
        image_target = "windows";
#else
        image_target = "linux";
#endif
    }
    if (!tessera::compiler::image_target_known(image_target)) {
        report(outcome, true,
               "tessera_codegen: `--target " + image_target + "` is not a target: windows, linux");
        outcome.exit_code = 2;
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
    if (!internal::load_project_contributions(*identity, outcome, contributions,
                                              options.asset_manifest)) {
        return outcome;
    }
    // The manifest the front end reads, with the project's `fetch` bases: always present, so an
    // undeclared base rejects every `fetch` even in a project with no `ui/services.json`.
    services::ServicesManifest front_end_services =
        contributions.services.value_or(services::ServicesManifest{});
    front_end_services.fetch_bases = identity->fetch_base_urls;
    const services::ServicesManifest* const services_ptr = &front_end_services;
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
    std::set<std::string> used_hooks;
    front_end.used_hooks = options.used_hooks_path.empty() ? nullptr : &used_hooks;
    front_end.image_target = image_target;
    front_end.defaulted_catalog_keys = options.extract_catalog ? &catalog.defaulted : nullptr;
    front_end.catalog_keys = catalog.loaded ? &catalog.keys : nullptr;
    front_end.used_catalog_keys = catalog.loaded ? &catalog.used : nullptr;
    front_end.allowed_hooks = identity->has_hooks_allowed ? &identity->hooks_allowed : nullptr;
    front_end.hooks_strict = identity->hooks_strict;
    // Project-relative names are required with a salt (they feed the ids) and with package roots
    // (bare specifiers match against them); either way the form is POSIX and checkout-independent.
    const bool project_paths = !identity->salt.empty() || !identity->packages.empty();
    std::vector<std::unique_ptr<SourceFile>> sources =
        internal::load_source_files(options, *identity, front_end, services_ptr, outcome);
    if (sources.empty() && outcome.exit_code != 0) {
        return outcome;
    }
    detail::finish_sources(sources, *identity, front_end, services_ptr);
    if (!internal::check_sources(sources, outcome)) {
        return outcome;
    }
    if (!options.used_hooks_path.empty()) {
        outcome.used_hooks.assign(used_hooks.begin(), used_hooks.end());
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
    // Issue #1432 slice 6: the project's element manifest is lowering input, so TSX
    // `<CustomElement element="...">` checks its props and lowers its manifest events.
    std::vector<lowering::CustomElementSpec> custom_elements;
    custom_elements.reserve(contributions.elements.size());
    for (const internal::ElementEntry& entry : contributions.elements) {
        lowering::CustomElementSpec spec;
        spec.id = entry.id;
        for (const internal::ElementProp& prop : entry.props) {
            spec.props.push_back(
                lowering::CustomElementPropSpec{prop.name, prop.type, prop.required});
        }
        for (const internal::ElementEvent& event : entry.events) {
            lowering::CustomElementEventSpec lowered_event;
            lowered_event.name = event.name;
            for (const auto& [field, type] : event.payload) {
                lowered_event.payload.push_back(
                    lowering::CustomElementPayloadFieldSpec{field, type});
            }
            spec.events.push_back(std::move(lowered_event));
        }
        spec.input = entry.input;
        custom_elements.push_back(std::move(spec));
    }
    // The same manifest schema reaches codegen's prop-bag builder and event adapters (issue
    // #1432); lowering's specs are the single source so the two halves agree.
    std::vector<CustomElementSchema> custom_element_schemas;
    custom_element_schemas.reserve(contributions.elements.size());
    for (const internal::ElementEntry& entry : contributions.elements) {
        CustomElementSchema schema;
        schema.id = entry.id;
        for (const internal::ElementProp& prop : entry.props) {
            schema.props.push_back(CustomElementPropSchema{prop.name, prop.type});
        }
        for (const internal::ElementEvent& event : entry.events) {
            CustomElementEventSchema schema_event;
            schema_event.name = event.name;
            for (const auto& [field, type] : event.payload) {
                schema_event.payload.push_back(CustomElementEventFieldSchema{field, type});
            }
            schema.events.push_back(std::move(schema_event));
        }
        schema.input = entry.input;
        custom_element_schemas.push_back(std::move(schema));
    }
    ir::optimize::PipelineReport optimized;
    lowering::ModuleLoweringResult lowered = lowering::lower_project(
        std::span<const lowering::ModuleSource>(module_sources), module_name, packages,
        stylesheet_files, std::span<const lowering::CustomElementSpec>(custom_elements),
        internal::pipeline_config(*identity, options), &optimized);
    if (!lowered) {
        const lowering::NodeLoweringErrors& errors = lowered.error();
        if (errors.empty()) {
            report(outcome, true, "lowering failed");
        } else {
            // The lowering names the project file a diagnostic belongs to; the entry's path is only
            // the fallback for the few errors that are about the whole project (#1223).
            jsx::Diagnostic first = errors.front();
            internal::hint_unfollowed_import(first, project_paths);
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
    module.dynamic_features = std::move(lowered_module.dynamic_features);

    if (!internal::assign_and_validate(module, *identity, options, outcome)) {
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
    if (!generate_files(module, *embeds, theme, options, custom_element_schemas, files, outcome,
                        options.inputs.front(), image_target)) {
        return outcome;
    }

    if (contributions.services) {
        // The editor typings for the services TSX may name (spec section 3 item 4); generated,
        // covered by --check.
        files.push_back({"services.d.ts", services::write_services_typings(*services_ptr)});
    }
    if (contributions.elements_manifest || !contributions.elements.empty()) {
        files.push_back(
            {"elements.d.ts", internal::write_elements_typings(contributions.elements)});
        files.push_back({"elements.g.hpp", internal::write_elements_registry_header(
                                               module.name, contributions.elements)});
        files.push_back({"elements.g.cpp",
                         internal::write_elements_registry(module.name, contributions.elements)});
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
    internal::add_config_file(module.name, *identity, files);

    if (!identity->salt.empty()) {
        // The manifest resolves the numeric ids to names and sources; it is generated, covered by
        // --check, and has no protected regions.
        files.push_back({"automation.manifest.json",
                         tessera::compiler::ids::write_manifest(module, identity->salt)});
    }

    internal::write_generated_files(options, *identity, module, files, outcome);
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
    if (tessera::detail::write_if_changed(options.list_outputs_path, text) ==
        tessera::detail::WriteResult::Failed) {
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
    if (!options.used_hooks_path.empty() && outcome.exit_code == 0) {
        internal::write_used_hooks(options.used_hooks_path, outcome);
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
