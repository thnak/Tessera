// SPDX-License-Identifier: MIT

// tessera_codegen: regenerate C++ from JSX/TSX through IR (docs/guides/developer-workflow.md).
//
// Exit codes: 0 ok; 1 diagnostics or drift; 2 usage/setup.
// `--check` validates that the output directory is current and never writes (CI gate);
// the default and `--write` regenerate, merging each file with its existing developer regions.

#include "regenerate.hpp"
#include "tessera/compiler/jsx/forms_codemod.hpp"
#include "tessera/detail/write_if_changed.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::string_view kUsage =
    "usage: tessera_codegen --out DIR [--check|--write] [--namespace NAME] [--salt SALT] "
    "[--root DIR] [--verbose] FILE.tsx...\n"
    "       tessera_codegen --emit-ir FILE [options] FILE.tsx...\n"
    "       tessera_codegen --emit-library-cpp FILE [options] FILE.tsx...\n"
    "       tessera_codegen --diagnostics-json FILE [options] FILE.tsx...\n"
    "       tessera_codegen --style-coverage FILE [options] FILE.tsx...\n"
    "       tessera_codegen --codemod-forms [--write] FILE.tsx...\n"
    "\n"
    "  --out DIR         output directory for the generated .hpp/.cpp files\n"
    "  --check           fail (exit 1) when DIR is out of date; writes nothing\n"
    "  --write           regenerate <Component>.g.hpp and scaffold missing developer files\n"
    "                    (default). The generated base is rewritten wholesale; the developer\n"
    "                    <Component>.hpp/.cpp are written once and never edited afterwards, only\n"
    "                    checked for missing bindings\n"
    "  --emit-ir FILE    write the canonical IR JSON of the lowered module and no C++\n"
    "  --ir-out FILE     alias of --emit-ir\n"
    "  --emit-library-cpp FILE\n"
    "                    write the build-time C++ translation unit that rebuilds the lowered\n"
    "                    library components as IR data (no --out needed)\n"
    "  --library-package NAME\n"
    "                    with --emit-library-cpp: the package the registry belongs to\n"
    "                    (default tessera-ui)\n"
    "  --library-package-version X.Y.Z\n"
    "                    with --emit-library-cpp: the manifest version the declarations came\n"
    "                    from, so a component is keyed by name plus package version\n"
    "  --style-coverage FILE\n"
    "                    write the style coverage report (ADR-088 slice 1) and no C++ (no --out\n"
    "                    needed)\n"
    "  --coverage-css FILE\n"
    "                    with --style-coverage: also analyse this stylesheet, which the app loads "
    "at\n"
    "                    run time (repeatable)\n"
    "  --stylesheets LIST\n"
    "                    also compile into the style tables the sheets the app's C++ attaches:\n"
    "                    LIST names one file per line, relative to the root, in attach order\n"
    "  --diagnostics-json FILE\n"
    "                    write the machine-readable diagnostics document and no C++ (no --out\n"
    "                    needed); an empty `diagnostics` array means the input is valid\n"
    "                    (docs/specs/compiler-diagnostics-v1.md)\n"
    "  --codemod-forms   rewrite react-hook-form + zod code (useForm, register, Controller,\n"
    "                    handleSubmit, formState, reset) into the explicit Form/Field TSX the\n"
    "                    forms shim lowers to; prints the result, or with --write replaces the\n"
    "                    file (docs/specs/forms-and-validation-v1.md section 10.4)\n"
    "  --catalog FILE    the default locale's JSON catalog: a t(\"key\") literal must be one of "
    "its\n"
    "                    message ids (docs/specs/store-i18n-shims-v1.md section 4.2). Without the\n"
    "                    flag the file is <i18n.catalogDir>/<i18n.defaultLocale>.json of\n"
    "                    tessera.json (defaults locales and en-US) when it exists\n"
    "  --strict-catalog  a catalog key that no t(\"key\") reads is an error, not a warning\n"
    "  --extract-catalog append each t(\"key\", \"Default\") whose key the catalog lacks to the\n"
    "                    default-locale catalog (the default converted to its ICU pattern)\n"
    "  --check-translations\n"
    "                    compare every other i18n.locales catalog with the default one: a missing\n"
    "                    or extra key is a warning (an error with --strict-catalog)\n"
    "  --import-i18next FILE --ns NAME --catalog-out FILE\n"
    "                    convert one i18next resource file to the flat catalog (ids prefixed\n"
    "                    `NAME.`) and merge it into FILE; with --check writes nothing and fails\n"
    "                    when FILE would change. Needs no input .tsx file and no --out\n"
    "  --embed-blobs     also write the serialized stylesheet blobs (<module>_stylesheets.hpp)\n"
    "                    for design time and hot reload; production embeds the constexpr\n"
    "                    tables of <module>_style_tables.hpp only (ADR-120)\n"
    "  --asset-manifest FILE\n"
    "                    the application's tessera_embed_assets manifest (a CMake `name = path`\n"
    "                    file); an add-on asset whose normalized name it already holds is a\n"
    "                    TESSERA_PACKAGE_COLLISION naming the manifest\n"
    "  --line-directives[=on|off]\n"
    "                    emit `#line <TSX line> \"<TSX file>\"` into the generated base, so a C++\n"
    "                    compiler error or debugger frame points at the TSX statement the code\n"
    "                    came from (issue #78). Default `off`; the generated project passes `on`\n"
    "                    for Debug builds and `off` for Release builds (`--no-line-directives` is\n"
    "                    the explicit off spelling, issue #1843)\n"
    "  --data-driven-template\n"
    "                    ADR-149 (opt-in): write the member bodies once into <Component>.g.cpp, "
    "as\n"
    "                    a non-template core the build must compile, instead of the header; a\n"
    "                    static View/Text subtree becomes a constexpr table. Off by default\n"
    "  --dev-dir DIR     where the developer classes (<Component>.hpp/.cpp) of every component "
    "live,\n"
    "                    instead of --out: a missing one is scaffolded there once, and the\n"
    "                    generated base finds it through the include path (-I DIR). --out then\n"
    "                    holds generated files only, so a child component has one definition\n"
    "  --list-outputs FILE\n"
    "                    after a successful run, write the path of every generated file of the\n"
    "                    import graph, one per line, sorted; a build system reads it for the\n"
    "                    output list of its custom command (developer files are not outputs)\n"
    "  --used-hooks FILE after a successful run, write every built-in hook name the compiled\n"
    "                    module calls, one per line, sorted: the source spelling and the "
    "canonical\n"
    "                    hooks its shims and custom hooks produced (issue #1559)\n"
    "  --amalgamate FILE after a successful write, write a C++ translation unit that includes\n"
    "                    every generated and scaffolded .cpp of this run in --out; a custom\n"
    "                    command compiles that one fixed source path (issue #1846)\n"
    "  --developer-unit FILE, --compiled-sources LIST\n"
    "                    write FILE, a translation unit that includes each developer .cpp of\n"
    "                    --dev-dir that LIST (one source path per line) does not name, so a class\n"
    "                    scaffolded by this run is compiled by the same build\n"
    "  --namespace NAME  C++ namespace / IR module name (default: first file stem)\n"
    "  --salt SALT       id salt, overriding `app.namespace` of tessera.json (found at --root or\n"
    "                    above the first input); with a salt every node gets a numeric uiId\n"
    "  --root DIR        project root that source paths in the ids are relative to (default: the\n"
    "                    directory of tessera.json, else of the first input)\n"
    "  --target TARGET   target platform id (`windows` or `linux`) whose image decoders decide\n"
    "                    build-time `<source type>` filtering (#1299 decision 2); default: the\n"
    "                    host platform\n"
    "  --verbose         report every file as written or unchanged\n"
    "  --remarks[=PASS]  also report what the optimize passes decided, all or one pass (ADR-097);\n"
    "                    in the diagnostics document they are records with severity `remark`\n"
    "  --dump-ir-after=PASS\n"
    "                    print the canonical IR JSON as it is after that optimize pass\n";

// `--codemod-forms`: no project, no output directory; one file in, one file (or stdout) out.
int run_forms_codemod(const std::vector<std::string>& inputs, bool in_place) {
    int exit_code = 0;
    for (const std::string& path : inputs) {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            std::cerr << "tessera_codegen: cannot read " << path << "\n";
            return 2;
        }
        const std::string source((std::istreambuf_iterator<char>(in)),
                                 std::istreambuf_iterator<char>());
        const tessera::compiler::jsx::FormsCodemodResult result =
            tessera::compiler::jsx::codemod_forms(source);
        for (const auto& diagnostic : result.diagnostics) {
            std::cerr << path << ":" << diagnostic.span.start.line << ":"
                      << diagnostic.span.start.column << ": "
                      << (diagnostic.severity == tessera::compiler::jsx::Severity::Error
                              ? "error"
                              : "warning")
                      << "[" << diagnostic.code << "]: " << diagnostic.message << "\n";
        }
        if (!result.ok()) {
            exit_code = 1;
            continue;
        }
        if (!in_place) {
            std::cout << result.text;
        } else if (result.changed) {
            if (tessera::detail::write_if_changed(path, result.text) ==
                tessera::detail::WriteResult::Failed) {
                std::cerr << "tessera_codegen: cannot write `" << path << "`\n";
                exit_code = 1;
            }
        }
    }
    return exit_code;
}

int usage_error(std::string_view message) {
    std::cerr << "tessera_codegen: " << message << "\n\n" << kUsage;
    return 2;
}

} // namespace

int main(int argc, char** argv) {
    tessera::compiler::codegen::cli::Options options;
    bool help = false;
    bool have_out = false;
    bool codemod_forms = false;
    bool write_flag = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
            help = true;
        } else if (arg == "--check") {
            options.check_only = true;
        } else if (arg == "--codemod-forms") {
            codemod_forms = true;
        } else if (arg == "--write") {
            options.check_only = false;
            write_flag = true;
        } else if (arg == "--verbose") {
            options.verbose = true;
        } else if (arg == "--line-directives" || arg == "--line-directives=on") {
            options.line_directives = true;
        } else if (arg == "--no-line-directives" || arg == "--line-directives=off") {
            options.line_directives = false;
        } else if (arg.starts_with("--line-directives=")) {
            return usage_error("`--line-directives=` takes `on` or `off`");
        } else if (arg == "--data-driven-template") {
            options.data_driven_template = true;
        } else if (arg == "--embed-blobs") {
            options.embed_blobs = true;
        } else if (arg == "--strict-catalog") {
            options.strict_catalog = true;
        } else if (arg == "--extract-catalog") {
            options.extract_catalog = true;
        } else if (arg == "--check-translations") {
            options.check_translations = true;
        } else if (arg == "--remarks") {
            options.remarks = true;
        } else if (arg.starts_with("--remarks=")) {
            options.remarks = true;
            options.remarks_pass = std::string(arg.substr(std::string_view("--remarks=").size()));
            if (options.remarks_pass.empty()) {
                return usage_error("`--remarks=` needs a pass name");
            }
        } else if (arg.starts_with("--dump-ir-after=")) {
            options.dump_ir_after =
                std::string(arg.substr(std::string_view("--dump-ir-after=").size()));
            if (options.dump_ir_after.empty()) {
                return usage_error("`--dump-ir-after=` needs a pass name");
            }
        } else if (arg == "--out" || arg == "--namespace" || arg == "--salt" || arg == "--root" ||
                   arg == "--target" || arg == "--emit-ir" || arg == "--ir-out" ||
                   arg == "--emit-library-cpp" || arg == "--library-package" ||
                   arg == "--library-package-version" || arg == "--diagnostics-json" ||
                   arg == "--style-coverage" || arg == "--catalog" || arg == "--dev-dir" ||
                   arg == "--coverage-css" || arg == "--stylesheets" || arg == "--list-outputs" ||
                   arg == "--used-hooks" || arg == "--amalgamate" || arg == "--import-i18next" ||
                   arg == "--ns" || arg == "--developer-unit" || arg == "--compiled-sources" ||
                   arg == "--catalog-out" || arg == "--asset-manifest") {
            if (i + 1 >= argc) {
                return usage_error("`" + std::string(arg) + "` needs a value");
            }
            const std::string value(argv[++i]);
            if (arg == "--out") {
                options.output_dir = value;
                have_out = true;
            } else if (arg == "--salt") {
                options.salt = value;
            } else if (arg == "--root") {
                options.root = value;
            } else if (arg == "--target") {
                options.target = value;
            } else if (arg == "--emit-ir" || arg == "--ir-out") {
                options.emit_ir_path = value;
            } else if (arg == "--emit-library-cpp") {
                options.emit_library_cpp_path = value;
            } else if (arg == "--library-package") {
                options.library_package = value;
            } else if (arg == "--library-package-version") {
                options.library_package_version = value;
            } else if (arg == "--dev-dir") {
                options.dev_dir = value;
            } else if (arg == "--list-outputs") {
                options.list_outputs_path = value;
            } else if (arg == "--used-hooks") {
                options.used_hooks_path = value;
            } else if (arg == "--amalgamate") {
                options.amalgamate_path = value;
            } else if (arg == "--developer-unit") {
                options.developer_unit_path = value;
            } else if (arg == "--compiled-sources") {
                options.compiled_sources_path = value;
            } else if (arg == "--catalog") {
                options.catalog_path = value;
            } else if (arg == "--import-i18next") {
                options.import_i18next_path = value;
            } else if (arg == "--ns") {
                options.import_ns = value;
            } else if (arg == "--catalog-out") {
                options.catalog_out_path = value;
            } else if (arg == "--asset-manifest") {
                options.asset_manifest = value;
            } else if (arg == "--diagnostics-json") {
                options.diagnostics_json_path = value;
            } else if (arg == "--style-coverage") {
                options.style_coverage_path = value;
            } else if (arg == "--stylesheets") {
                options.stylesheet_list_path = value;
            } else if (arg == "--coverage-css") {
                options.coverage_css_paths.emplace_back(value);
            } else {
                options.module_name = value;
            }
        } else if (!arg.empty() && arg.front() == '-') {
            return usage_error("unknown option `" + std::string(arg) + "`");
        } else {
            options.inputs.emplace_back(arg);
        }
    }

    if (help) {
        std::cout << kUsage;
        return 0;
    }
    if (codemod_forms) {
        if (options.inputs.empty()) {
            return usage_error("no input .tsx file");
        }
        return run_forms_codemod(options.inputs, write_flag);
    }
    const bool importing = !options.import_i18next_path.empty();
    const bool emits =
        importing || !options.emit_ir_path.empty() || !options.emit_library_cpp_path.empty() ||
        !options.diagnostics_json_path.empty() || !options.style_coverage_path.empty();
    if (!have_out && !emits) {
        return usage_error("--out is required");
    }
    if (options.inputs.empty() && !importing) {
        return usage_error("no input .tsx file");
    }

    const tessera::compiler::codegen::cli::Outcome outcome =
        tessera::compiler::codegen::cli::run(options);
    for (const auto& message : outcome.messages) {
        if (message.is_error) {
            std::cerr << message.text << "\n";
        } else {
            std::cout << message.text << "\n";
        }
    }
    for (const std::string& dump : outcome.ir_dumps) {
        std::cout << dump << "\n";
    }
    return outcome.exit_code;
}
