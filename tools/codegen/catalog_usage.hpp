// SPDX-License-Identifier: MIT

#pragma once

#include "catalog_keys.hpp"
#include "diagnostic_record.hpp"
#include "diagnostics_json.hpp"
#include "project_walk.hpp"
#include "scene_project.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"

#include <set>
#include <string>
#include <string_view>
#include <vector>

// The project-wide unused-key report of the designer (#1197, docs/specs/store-i18n-shims-v1.md
// section 4.2). The designer previews one entry, so the walk only parses the files it reaches; a
// catalog key is unused only when NO source of the project reads it, so this pass parses every
// staged source once more with `FrontEndOptions::used_catalog_keys`, exactly the set the CLI
// collects.
namespace tessera::compiler::codegen::cli::internal {

// The ids of `keys` that no `t("key")` literal of any source reads, in key order. Nothing when a
// source does not parse even so: a half-typed file may hide a read, and a warning that is wrong
// while the author types is worse than none until the file parses again.
[[nodiscard]] inline std::vector<std::string>
unused_catalog_keys(const ProjectInput& project, const std::set<std::string>& keys) {
    namespace jsx = tessera::compiler::jsx;
    std::set<std::string> used;
    for (const ProjectFile& file : project.sources) {
        // Parsed as the walk parses it (imported namespaces seeded), so a source reading an
        // imported enum does not switch the whole report off (#1202).
        jsx::ModuleParseResult parsed = ProjectWalk::parse_source(project.sources, file);
        if (parsed.root == nullptr || parsed.has_errors()) {
            return {};
        }
        jsx::SourceMap map(file.text);
        jsx::DiagnosticSink sink(map, jsx::Limits{});
        jsx::FrontEndOptions options;
        options.catalog_keys = &keys;
        options.used_catalog_keys = &used;
        // An unknown key is the walk's error to report; only the reads are wanted here.
        (void)jsx::expand_custom_hooks(*parsed.root, map, options, sink);
    }
    std::vector<std::string> unused;
    for (const std::string& key : keys) {
        if (used.count(key) == 0) {
            unused.push_back(key);
        }
    }
    return unused;
}

// One `TESSERA_I18N_UNUSED_KEY` warning per unused key, spanned at the key's member in the catalog
// text so a Problems row jumps to it. Empty for a project with no catalog path, an unreadable
// catalog, or keys that are all used: the document is then exactly what it was.
[[nodiscard]] inline std::vector<DiagnosticRecord>
unused_catalog_key_records(const ProjectInput& project) {
    std::vector<DiagnosticRecord> records;
    if (project.catalog_path.empty() || project.catalog.empty()) {
        return records;
    }
    const auto keys = parse_catalog_keys(project.catalog);
    if (!keys) {
        return records;
    }
    for (const std::string& key : unused_catalog_keys(project, *keys)) {
        DiagnosticRecord record;
        record.code = "TESSERA_I18N_UNUSED_KEY";
        record.severity = "warning";
        record.message = "catalog key `" + key + "` is not read by any t() call of the project";
        const std::string member = "\"" + key + "\"";
        const std::size_t at = project.catalog.find(member);
        record.span =
            css_span(project.catalog_path, project.catalog, at == std::string_view::npos ? 0 : at);
        records.push_back(std::move(record));
    }
    return records;
}

} // namespace tessera::compiler::codegen::cli::internal
