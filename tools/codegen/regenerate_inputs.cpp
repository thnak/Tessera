// SPDX-License-Identifier: MIT

// Loading the .tsx sources of a codegen run: the named inputs and, when the project has a salt or
// package roots, their import closure (issue #70). Split out of `regenerate.cpp` when the
// symlink-confinement check (#1475) pushed that unit past its size baseline.
//
// Every file read from the project tree is resolved with `fs::weakly_canonical` and refused unless
// it is under the canonical project root, so an input or an import that is (or goes through) a
// symbolic link out of the project is never compiled (docs/design/security.md section 2).

#include "project_identity.hpp"
#include "regenerate_inputs.hpp"
#include "regenerate_source_file.hpp"
#include "shim_imports.hpp"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {

namespace fs = std::filesystem;

namespace {

// The file on disk an input names: relative to `base_dir` when the caller gave one, else as the
// command line spelled it (relative to the working directory, or absolute).
fs::path disk_input(const Options& options, const std::string& input) {
    return options.base_dir.empty() ? fs::path(input)
                                    : fs::path(options.base_dir) / fs::path(input);
}

} // namespace

std::vector<std::unique_ptr<detail::SourceFile>>
load_source_files(const Options& options, const ProjectIdentity& identity,
                  const jsx::FrontEndOptions& front_end, const services::ServicesManifest* services,
                  Outcome& outcome) {
    std::vector<std::unique_ptr<detail::SourceFile>> sources;
    const bool project_paths = !identity.salt.empty() || !identity.packages.empty();
    std::vector<std::pair<std::string, fs::path>> pending; // (project path, file on disk)
    std::set<std::string> seen;
    for (const std::string& input : options.inputs) {
        std::string path = input;
        if (project_paths) {
            const fs::path& root = identity.root;
            std::error_code relative_error;
            const fs::path relative =
                fs::relative(fs::absolute(disk_input(options, input)), root, relative_error);
            if (relative_error || relative.empty() || *relative.begin() == "..") {
                report(outcome, true,
                       "tessera_codegen: `" + input + "` is outside the project root `" +
                           root.generic_string() + "`");
                outcome.exit_code = 2;
                return {};
            }
            path = relative.generic_string();
        }
        if (seen.insert(path).second) {
            pending.emplace_back(std::move(path), disk_input(options, input));
        }
    }
    while (!pending.empty()) {
        std::pair<std::string, fs::path> next = std::move(pending.front());
        pending.erase(pending.begin());
        // Every file the run reads from the project tree is resolved and judged against the
        // canonical root first, so an input or an import that is (or goes through) a symbolic link
        // out of the project is refused rather than compiled (#1475).
        if (project_paths && !inside_project_root(identity, next.second)) {
            report(outcome, true,
                   "tessera_codegen: `" + next.first + "` resolves outside the project root `" +
                       identity.root.generic_string() + "`");
            outcome.exit_code = 2;
            return {};
        }
        std::optional<std::string> text = read_file(next.second);
        if (!text) {
            report(outcome, true,
                   "tessera_codegen: cannot read `" + next.second.generic_string() + "`");
            outcome.exit_code = 2;
            return {};
        }
        sources.push_back(std::make_unique<detail::SourceFile>(
            std::move(next.first), std::move(*text), identity.limits, front_end, services, true));
        // Import closure (issue #70): follow each loaded file's imports; lowering reports misses.
        const detail::SourceFile& source = *sources.back();
        if (!project_paths || !source.parses()) {
            continue;
        }
        std::vector<std::string> specifiers;
        for (const jsx::ModuleItem& item : source.parsed.root->items) {
            if (item.kind != jsx::ItemKind::Import || item.side_effect) {
                continue;
            }
            specifiers.push_back(item.source);
            internal::for_each_shim_import(
                item, [&](std::string_view specifier) { specifiers.emplace_back(specifier); });
        }
        for (const std::string& specifier : specifiers) {
            std::optional<std::string> target = import_target(source.path, specifier, identity);
            // A helper module is commonly `.ts` (ADR-128); the `.tsx` spelling wins when both
            // exist.
            std::error_code script_error;
            if (target && !fs::is_regular_file(identity.root / fs::path(*target), script_error) &&
                fs::is_regular_file(identity.root / fs::path(ts_variant(*target)), script_error)) {
                target = ts_variant(*target);
            }
            if (!target || !seen.insert(*target).second) {
                continue;
            }
            const fs::path target_disk = identity.root / fs::path(*target);
            std::error_code file_error;
            if (!inside_project_root(identity, target_disk)) {
                report(outcome, true,
                       "tessera_codegen: `" + *target + "` resolves outside the project root `" +
                           identity.root.generic_string() + "`");
                outcome.exit_code = 2;
                return {};
            }
            if (!fs::is_regular_file(target_disk, file_error)) {
                seen.erase(*target);
                continue;
            }
            pending.emplace_back(*target, target_disk);
        }
    }
    return sources;
}

void hint_unfollowed_import(jsx::Diagnostic& diagnostic, bool project_paths) {
    if (!project_paths && diagnostic.code == "TESSERA_IR_UNRESOLVED" &&
        diagnostic.message.starts_with("import `.")) {
        diagnostic.suggestion = "imports are followed only in a project: add tessera.json with "
                                "`app.namespace`, or name every file on the command line";
    }
}

} // namespace tessera::compiler::codegen::cli::internal
