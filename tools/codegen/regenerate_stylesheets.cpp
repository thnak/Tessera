// SPDX-License-Identifier: MIT

// Stylesheet collection of the codegen CLI (issues #80, #463): which CSS files a run embeds, and
// which text each embedded blob compiles.

#include "regenerate_stylesheets.hpp"
#include "tessera/compiler/css_module/module_scan.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace fs = std::filesystem;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;

// The design's gate is the file's own suffix, not the form of the import
// (docs/design/css-isolation.md): a `*.module.css` is scoped at compile time whoever imports it.
// Keying on the path also makes `blob_text` a function of (path, bytes) alone, so a file imported
// both for effect and for its class map yields the same single entry in either order.
constexpr std::string_view kModuleSuffix = ".module.css";

// The file an importer names, with the driver's rule for a command-line input: relative to
// `base_dir` when the caller gave one (the MCP server), else as the run spells the path.
fs::path importer_on_disk(const Options& options, std::string_view importer) {
    return options.base_dir.empty() ? fs::path(importer)
                                    : fs::path(options.base_dir) / fs::path(importer);
}

bool already_collected(const std::vector<StylesheetSource>& sheets, std::string_view path) {
    return std::any_of(sheets.begin(), sheets.end(),
                       [&](const StylesheetSource& sheet) { return sheet.path == path; });
}

// The canonical form of a path, for the containment check; nullopt on a filesystem error.
std::optional<fs::path> canonical_path(const fs::path& path) {
    std::error_code error;
    fs::path canonical = fs::weakly_canonical(path, error);
    if (error) {
        return std::nullopt;
    }
    return canonical;
}

// True when `target` is `root` or below it, comparing path components (so `/a/b` is inside `/a`
// but `/a-b` is not).
bool is_inside(const fs::path& root, const fs::path& target) {
    auto root_part = root.begin();
    auto target_part = target.begin();
    for (; root_part != root.end(); ++root_part, ++target_part) {
        if (target_part == target.end() || *root_part != *target_part) {
            return false;
        }
    }
    return true;
}

// The sheets of `--stylesheets` (issue #1942). The list is written by the build, so unlike a TSX
// import its paths are trusted and may name a file outside the project root.
bool collect_attached(const Options& options, const ProjectIdentity& identity,
                      std::vector<StylesheetSource>& sheets, Outcome& outcome) {
    if (options.stylesheet_list_path.empty()) {
        return true;
    }
    const auto fail = [&](const std::string& message) {
        report(outcome, true, message);
        outcome.exit_code = 1;
        return false;
    };
    const std::optional<std::string> list = read_file(options.stylesheet_list_path);
    if (!list) {
        return fail("tessera_codegen: cannot read `" + options.stylesheet_list_path + "`");
    }
    const fs::path root =
        fs::absolute(identity.root.empty() ? fs::path(".") : identity.root).lexically_normal();
    for (std::size_t start = 0; start < list->size();) {
        const std::size_t end = std::min(list->find('\n', start), list->size());
        std::string_view line = std::string_view(*list).substr(start, end - start);
        start = end + 1;
        if (line.ends_with('\r')) {
            line.remove_suffix(1);
        }
        if (line.empty()) {
            continue;
        }
        const fs::path on_disk = (root / fs::path(line)).lexically_normal();
        // Root-relative, so the generated header does not depend on where the checkout is.
        const fs::path relative = on_disk.lexically_relative(root);
        std::string path = (relative.empty() ? on_disk : relative).generic_string();
        if (already_collected(sheets, path)) {
            return fail(path + ":1:1: TESSERA_CSS_DUPLICATE_SHEET: the stylesheet `" + path +
                        "` is listed twice, or listed and imported by a source");
        }
        std::optional<std::string> text = read_file(on_disk);
        if (!text) {
            return fail(path + ":1:1: TESSERA_CSS_READ: cannot read the stylesheet `" + path + "`");
        }
        std::string blob_text = *text;
        sheets.push_back(StylesheetSource{std::move(path), std::move(*text), std::move(blob_text),
                                          on_disk, true});
    }
    return true;
}

} // namespace

bool collect_stylesheets(std::span<const std::unique_ptr<detail::SourceFile>> sources,
                         const Options& options, const ProjectIdentity& identity,
                         bool project_paths, std::vector<StylesheetSource>& sheets,
                         Outcome& outcome) {
    for (const std::unique_ptr<detail::SourceFile>& file : sources) {
        const detail::SourceFile& source = *file;
        if (!source.parses()) {
            continue; // the driver reports a parse failure before it asks for stylesheets
        }
        for (const jsx::ModuleItem& item : source.parsed.root->items) {
            // A CSS module is collected whether it is imported for its class map or only for
            // effect (issue #463): either way the page's styles come from this file.
            if (item.kind != jsx::ItemKind::Import ||
                (!item.side_effect && item.css_module_binding.empty())) {
                continue;
            }
            const std::size_t slash = source.path.rfind('/');
            std::string path = lowering::join_project_path(
                slash == std::string::npos ? std::string_view()
                                           : std::string_view(source.path).substr(0, slash),
                item.source);
            if (already_collected(sheets, path)) {
                continue;
            }
            const fs::path on_disk =
                project_paths
                    ? identity.root / fs::path(path)
                    : (importer_on_disk(options, source.path).parent_path() / fs::path(item.source))
                          .lexically_normal();
            // A stylesheet path is untrusted project input: a symlink along it must not take the
            // build outside the project root (#1475).
            if (project_paths) {
                if (!inside_project_root(identity, on_disk)) {
                    report(outcome, true,
                           path + ":1:1: TESSERA_SEC_PATH_ESCAPE: the stylesheet `" + path +
                               "` resolves outside the project root");
                    outcome.exit_code = 1;
                    return false;
                }
            } else {
                // Unsalted mode has no project-relative path to build from, so the import is
                // resolved on disk; a `..` chain must not let it name a file outside the root
                // (#1509). The salted branch is already contained by `join_project_path`.
                const std::optional<fs::path> canonical_root = canonical_path(identity.root);
                const std::optional<fs::path> canonical_import = canonical_path(on_disk);
                if (!canonical_root || !canonical_import ||
                    !is_inside(*canonical_root, *canonical_import)) {
                    report(outcome, true,
                           path + ":1:1: TESSERA_SEC_PATH_ESCAPE: the stylesheet import `" +
                               item.source + "` leaves the project root `" +
                               identity.root.generic_string() + "`");
                    outcome.exit_code = 1;
                    return false;
                }
            }
            std::optional<std::string> text = read_file(on_disk);
            if (!text) {
                // A missing file stays the lowering's error at the import's span
                // (TESSERA_IR_STYLESHEET_MISSING); an existing file the CLI cannot read is a build
                // failure, because nothing else would report it.
                std::error_code exists_error;
                if (fs::exists(on_disk, exists_error)) {
                    report(outcome, true,
                           path + ":1:1: TESSERA_CSS_READ: cannot read the stylesheet `" + path +
                               "`");
                    outcome.exit_code = 1;
                    return false;
                }
                continue;
            }
            std::string blob_text = *text;
            if (path.ends_with(kModuleSuffix)) {
                // The blob must define the scoped names the lowering puts on `className`; the
                // stylesheet text the lowering hashes stays the file's own bytes (issue #463).
                const auto scan = css_module::scan_module_css(path, *text);
                if (!scan) {
                    report(outcome, true,
                           path + ":1:1: " + scan.error().code + ": " + scan.error().message);
                    outcome.exit_code = 1;
                    return false;
                }
                blob_text = scan->rewritten;
            }
            sheets.push_back(
                StylesheetSource{std::move(path), std::move(*text), std::move(blob_text), on_disk});
        }
    }
    return collect_attached(options, identity, sheets, outcome);
}

} // namespace tessera::compiler::codegen::cli::internal
