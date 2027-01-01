// SPDX-License-Identifier: MIT

#pragma once

#include "diagnostics_json.hpp"

#include <string>
#include <vector>

// The codegen CLI driver, shared by tools/codegen/main.cpp and the CLI tests. Kept separate from
// the tessera_codegen library so the library keeps its IR-only dependency (AGENTS.md non-negotiable
// 4); the driver is the one place that may read JSX and call the front end.
namespace tessera::compiler::codegen::cli {

struct Options {
    std::vector<std::string> inputs; // .tsx files, as given on the command line
    std::string output_dir;
    std::string module_name; // --namespace; empty derives it from the first input
    bool check_only = false; // --check (mutually exclusive with the default --write)
    bool verbose = false;
    // --salt: overrides the id salt. By default the salt is `app.namespace` of the tessera.json at
    // --root or found above the first input (docs/specs/project-config-v1.md); with neither, the
    // identity stays unassigned. With a salt every component and node gets its numeric identity
    // (docs/specs/automation-ids-v1.md section 2) and the IR must validate completely.
    std::string salt;
    // --root: the project root that source paths in the ids are relative to (default: the
    // directory of the tessera.json that was found, else of the first input), so ids do not depend
    // on where the project is checked out.
    std::string root;
    // --target: the target platform id whose image decode table decides build-time format
    // filtering (#1299 decision 2, #1359). Default: the host platform (`windows` on Windows, else
    // `linux`). Must be a row of the capability table (`windows`, `linux`).
    std::string target;
    // --emit-ir FILE: write the canonical IR JSON of the lowered module and generate no C++
    // (docs/specs/ir-v1.md). --out is not required.
    std::string emit_ir_path;
    // --emit-library-cpp FILE: write a C++ translation unit that rebuilds the lowered components as
    // IR data. This is the build-time path for packages/tessera-ui/*.tsx (issue #70); --out is not
    // required. The TSX sources are the source of truth, so an unlowerable source fails the run.
    std::string emit_library_cpp_path;
    // --library-package NAME / --library-package-version X.Y.Z: the package the generated library
    // registry belongs to and the version its declarations were lowered from (ADR-140 section 4).
    // The build reads the version from the package's `tessera-package.json` and passes it here, so
    // the generated registry's key is name plus the manifest version.
    std::string library_package = "tessera-ui";
    std::string library_package_version;
    // --diagnostics-json FILE: write the machine-readable diagnostics document
    // (docs/specs/compiler-diagnostics-v1.md) and generate nothing. The preview page calls the same
    // serializer through the Wasm entry point, which is what makes native and browser diagnostics
    // comparable (issue #165, docs/design/compiler-wasm.md section 6).
    std::string diagnostics_json_path;
    // --style-coverage FILE: write the style coverage report (tools/codegen/style_coverage.hpp,
    // ADR-088 slice 1): which elements and rules the build could resolve ahead of time, and why the
    // rest not. Generates no C++; --out is not required.
    std::string style_coverage_path;
    // --coverage-css FILE (repeatable): a stylesheet the app loads at run time and the build
    // therefore does not see (guibench loads ui/app.css from main.cpp), added to the ones the
    // sources import.
    std::vector<std::string> coverage_css_paths;
    // --stylesheets LIST: a file naming, one path per line and relative to the root, the sheets the
    // app's C++ attaches. They are compiled into `<module>_style_tables.hpp` after the imported
    // sheets, in the listed order, so the app registers them without parsing CSS at startup
    // (issue #1942). The paths are build configuration, not TSX input, so they may leave the root.
    std::string stylesheet_list_path;
    // --line-directives[=on|off]: emit `#line <tsx-line> "<tsx-file>"` into the generated base so a
    // C++ compiler error or a debugger frame points at the TSX statement the code came from, not at
    // a line of the generated header (issue #78, #1843). The CLI default is off: Release builds and
    // `--check` runs keep the byte-identical output, while the generated project's build rule
    // passes `on` for Debug and `off` for Release. `--no-line-directives` is the explicit off
    // spelling.
    bool line_directives = false;
    // --data-driven-template: ADR-149 (issue #1893). Non-template cores in `<Component>.g.cpp` and
    // constexpr tables for static subtrees. Off by default: opt-in until the ADR is accepted.
    bool data_driven_template = false;
    // --embed-blobs: also write the serialized stylesheet blobs (`<module>_stylesheets.hpp`) for
    // design-time and hot-reload loading (ADR-048). Production embeds the constexpr tables of
    // `<module>_style_tables.hpp` only (ADR-120), so the default writes no blob.
    bool embed_blobs = false;
    // --asset-manifest PATH: the application's own `tessera_embed_assets` manifest (a CMake
    // `name = path` file). Add-on asset names are checked against it, so a name the application
    // already embeds is a build error naming the manifest instead of a first-bundle-wins lookup
    // (docs/specs/add-on-manifest-v1.md "Stylesheets, assets, shaders and native sources").
    // Empty leaves the application set unchecked, as before this flag existed.
    std::string asset_manifest;
    // --catalog FILE: the default locale's JSON catalog. Its message ids are the key set a
    // `t("key")` literal of the i18n shim is checked against; empty leaves the keys unchecked.
    std::string catalog_path;
    // --strict-catalog: a catalog key no `t("key")` of the compiled project reads is an error
    // instead of a `TESSERA_I18N_UNUSED_KEY` warning (i18n-v1.md section 8.1: "unused keys fail
    // CI"). A run that compiles only part of a project would report keys used elsewhere, so the
    // warning is the default.
    bool strict_catalog = false;
    // --import-i18next FILE (with --ns NAME and --catalog-out FILE): convert one i18next resource
    // file into the flat catalog, merged into the catalog file (ADR-106). Generates no C++; no
    // inputs and no --out are needed. `--check` reports drift and writes nothing.
    std::string import_i18next_path;
    std::string import_ns;
    std::string catalog_out_path;
    // --extract-catalog: after a clean run, append every `t("key", "Default")` whose key the
    // catalog lacks to the default-locale catalog (the `--catalog` file, else the one
    // `tessera.json` names; created when absent), the default converted to its ICU pattern.
    // `--check` reports it as drift and writes nothing.
    bool extract_catalog = false;
    // --check-translations: compare every other `i18n.locales` catalog (`<catalogDir>/<tag>.json`)
    // with the default one: a missing file or key is `TESSERA_I18N_MISSING_TRANSLATION`, a key the
    // default lacks `TESSERA_I18N_EXTRA_KEY`; warnings, errors with `--strict-catalog`.
    bool check_translations = false;
    // `base_dir`: the directory `inputs` are relative to when it is not empty. The inputs then stay
    // the project-relative names the diagnostics print (`ui/App.tsx`), and no process-wide current
    // directory is involved. The `tessera-mcp` server uses it to compile a folder that is not the
    // working directory; the CLI leaves it empty and keeps its working-directory behaviour.
    std::string base_dir;
    // `query`: the in-memory twin of `--diagnostics-json`: run the same stages, generate nothing,
    // write no file. The caller builds the document from `Outcome` with `diagnostics_document`.
    bool query = false;
    // `capture_ir` (with `query`): on a clean run keep the canonical IR JSON of the lowered module
    // in `Outcome::ir_json`, as `--emit-ir` would write it.
    bool capture_ir = false;
    // `dry_run`: compute what a write would produce and report it in `Outcome::generated` and
    // `Outcome::scaffolded`, but create no directory and write no file. The `tessera-mcp`
    // `generate` tool uses it for its default mode. Drift is `Outcome::drift`, not a message, so a
    // caller reports it in its own words.
    bool dry_run = false;
    // `collect_generated`: keep the generated files' text in `Outcome::generated` on any run that
    // reaches generation (a write run too), so a caller can return it without reading the disk.
    bool collect_generated = false;
    // --dev-dir: the directory that holds the developer classes (`<Component>.hpp/.cpp`). Empty
    // keeps them in `output_dir`, next to the generated base. With a directory, a missing class is
    // scaffolded there and `output_dir` receives generated files only, so a child component's
    // header resolves through the include path to the one developer class instead of a scaffold
    // stub that sits beside the generated include (#1224).
    std::string dev_dir;
    // --list-outputs: after a successful run, write the generated files' paths (in `output_dir`,
    // sorted, one per line) to this file so a build rule can declare them as outputs (#1224).
    std::string list_outputs_path;
    // --used-hooks FILE: after a successful run, write every built-in hook name the compiled module
    // calls, sorted and one per line: the source-level spelling and the canonical hooks its shims
    // and custom hooks produced (issue #1559). The build merges this set into the app variant
    // manifest (`tessera_add_app`, platform-caps-v1 section 9).
    std::string used_hooks_path;
    // --amalgamate: after a successful write, write one C++ translation unit that includes every
    // generated and scaffolded `.cpp` of the module in `output_dir`. A build system that runs the
    // compiler as a custom command then has one fixed source path to compile without knowing the
    // import graph at configure time (issue #1846, tessera_add_app).
    std::string amalgamate_path;
    // --developer-unit FILE with --compiled-sources LIST: write a second translation unit that
    // includes each developer `<Component>.cpp` of `dev_dir` that LIST (one path per line, the
    // sources the build already compiles) does not name. A class scaffolded by this run is then
    // compiled by this same build, and a listed one is never compiled twice (gap V-23).
    std::string developer_unit_path;
    std::string compiled_sources_path;
    // --remarks[=PASS]: also report what the optimize passes decided (ADR-097 section 4), as
    // `remark` records of the diagnostics document and lines on the console. `remarks_pass`
    // limits them to one pass; empty means all.
    bool remarks = false;
    std::string remarks_pass;
    // --dump-ir-after=PASS: print the canonical IR JSON as it is after that pass. The optimize
    // stage runs inside lowering, so the module has no ids yet when a salt would assign them.
    std::string dump_ir_after;
};

// One reported message. `text` is the human form the CLI prints (unchanged); `record` is the same
// diagnostic with its span intact, filled at the points that already hold a `jsx::Diagnostic` or an
// `ir::IrDiagnostic`. A message with no source location leaves the record's span empty rather than
// inventing a position (docs/specs/compiler-diagnostics-v1.md section 2).
struct Message {
    bool is_error = false;
    std::string text;
    DiagnosticRecord record;
    // An optimize remark (`--remarks`): its record has severity `remark`, not `warning`.
    bool is_remark = false;
};

// How a generated file compares with the file on disk before the run.
enum class GeneratedStatus {
    New,       // not on disk
    Changed,   // on disk with other bytes
    Unchanged, // on disk with the same bytes
};

struct GeneratedEntry {
    std::string path; // relative to the output directory
    std::string text;
    GeneratedStatus status = GeneratedStatus::New;
};

struct Outcome {
    // 0: ok; 1: diagnostics or drift; 2: usage/setup.
    int exit_code = 0;
    std::vector<Message> messages;
    // Set only by `Options::capture_ir` on a run that reached the IR without a diagnostic.
    std::string ir_json;
    // Set by `Options::dry_run` / `collect_generated`: every generated file of the run (path
    // relative to the output directory, in generation order), how it compares with the file on
    // disk before the run, and the developer-class files that are missing and would be scaffolded.
    std::vector<GeneratedEntry> generated;
    std::vector<std::string> scaffolded;
    bool drift = false; // some generated file is new or differs from the disk (dry run only)
    // `--dump-ir-after`: the IR JSON the flag asked for; the CLI prints it after the messages.
    std::vector<std::string> ir_dumps;
    // Set by `Options::used_hooks_path`: the sorted used-hook set of a clean run.
    std::vector<std::string> used_hooks;
};

// Regenerates the C++ of one project. Deterministic: first-error-only diagnostics, no partial
// output, and files are rewritten only when their merged content changed.
[[nodiscard]] Outcome run(const Options& options);

// The diagnostics records of a run, in report order: what `--diagnostics-json` writes and what the
// MCP `diagnostics` tool returns, built by this one function so the two cannot drift.
[[nodiscard]] std::vector<DiagnosticRecord> diagnostic_records(const Outcome& outcome);

// The whole document of a run: `primary_file` is the first input as the caller spelled it.
[[nodiscard]] std::string diagnostics_document(const Options& options, const Outcome& outcome);

} // namespace tessera::compiler::codegen::cli
