// SPDX-License-Identifier: MIT

#include "tessera/compiler/analysis/project_index.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace tessera::compiler::analysis {

namespace {

bool less(const Diagnostic& a, const Diagnostic& b) {
    if (a.span.file != b.span.file) {
        return a.span.file < b.span.file;
    }
    if (a.span.from != b.span.from) {
        return a.span.from < b.span.from;
    }
    if (a.span.to != b.span.to) {
        return a.span.to < b.span.to;
    }
    return a.code != b.code ? a.code < b.code : a.message < b.message;
}

bool has_errors(const FileIndex& index) {
    return std::ranges::any_of(index.diagnostics, [](const Diagnostic& d) {
        return d.severity == DiagnosticSeverity::Error;
    });
}

} // namespace

// The files a file's relative imports and re-exports reach, itself included. Package specifiers
// are not followed: the snapshot does not carry the package roots, so a bare import is a boundary.
std::set<FileId> ProjectIndex::import_closure(FileId root) const {
    std::set<FileId> seen{root};
    std::vector<FileId> pending{root};
    while (!pending.empty()) {
        const FileId id = pending.back();
        pending.pop_back();
        const auto entry = entries_.find(id);
        if (entry == entries_.end()) {
            continue;
        }
        const auto visit = [&](std::string_view specifier) {
            if (const auto target = resolve_path(id, specifier);
                target && seen.insert(*target).second) {
                pending.push_back(*target);
            }
        };
        for (const Symbol& symbol : entry->second.index.symbols) {
            if (symbol.kind == SymbolKind::Import && symbol.import_source.starts_with(".")) {
                visit(symbol.import_source);
            }
        }
        for (const ReExport& re_export : entry->second.index.re_exports) {
            if (re_export.source.starts_with(".")) {
                visit(re_export.source);
            }
        }
    }
    return seen;
}

std::vector<Diagnostic> ProjectIndex::diagnostics(std::optional<FileId> only) const {
    std::vector<Diagnostic> out;
    // Top-level component declarations by name, in file id then source order.
    std::map<std::string, std::vector<const Symbol*>> components;
    for (const auto& [id, entry] : entries_) {
        out.insert(out.end(), entry.index.diagnostics.begin(), entry.index.diagnostics.end());
        for (const Symbol& symbol : entry.index.symbols) {
            if (symbol.kind == SymbolKind::Component && symbol.parent.empty()) {
                components[symbol.name].push_back(&symbol);
            }
            if (!symbol.import_source.starts_with(".") || !entry.index.indexed) {
                continue;
            }
            if (symbol.kind == SymbolKind::CssModule) {
                // A warning: a snapshot may legitimately carry only the source files.
                if (!resolve_path(id, symbol.import_source)) {
                    out.push_back(
                        Diagnostic{symbol.span,
                                   DiagnosticSeverity::Warning,
                                   "TESSERA_ANALYSIS_IMPORT_FILE",
                                   "no file in the project matches '" + symbol.import_source + "'",
                                   std::nullopt,
                                   {}});
                }
            } else if (symbol.kind == SymbolKind::Import && !symbol.target.resolved() &&
                       symbol.target.reason == Unresolved::ImportUnresolved) {
                const std::optional<FileId> target = resolve_path(id, symbol.import_source);
                if (!target) {
                    out.push_back(
                        Diagnostic{symbol.span,
                                   DiagnosticSeverity::Error,
                                   "TESSERA_ANALYSIS_IMPORT_FILE",
                                   "no file in the project matches '" + symbol.import_source + "'",
                                   std::nullopt,
                                   {}});
                } else if (!has_errors(entries_.at(*target).index)) {
                    // A file that did not parse cleanly may have lost the export; its own
                    // diagnostics are the cause, so the import is not reported on top of them.
                    out.push_back(Diagnostic{symbol.span,
                                             DiagnosticSeverity::Error,
                                             "TESSERA_ANALYSIS_IMPORT_NAME",
                                             "'" + symbol.import_source + "' does not export '" +
                                                 symbol.import_name + "'",
                                             std::nullopt,
                                             {}});
                }
            }
        }
    }
    // A component name is project-wide unique only inside one compilation: the files an entry
    // reaches through its imports (the native lowering's rule). Two declarations that no file
    // reaches together, such as a styled component and the behavior primitive of the same name in
    // a package subfolder, are different modules and never collide.
    std::map<FileId, std::set<FileId>> closures;
    for (const auto& [name, declared] : components) {
        if (declared.size() < 2) {
            continue;
        }
        std::map<const Symbol*, const Symbol*> partner; // a conflicting declaration and another one
        for (const auto& [root, entry] : entries_) {
            const auto cached = closures.try_emplace(root);
            if (cached.second) {
                cached.first->second = import_closure(root);
            }
            std::vector<const Symbol*> visible;
            for (const Symbol* symbol : declared) {
                if (cached.first->second.contains(symbol->span.file)) {
                    visible.push_back(symbol);
                }
            }
            for (std::size_t i = 0; visible.size() > 1 && i < visible.size(); ++i) {
                partner.try_emplace(visible[i], visible[i == 0 ? 1 : 0]);
            }
        }
        for (const Symbol* declaration : declared) {
            const auto found = partner.find(declaration);
            if (found == partner.end()) {
                continue;
            }
            const Symbol& other = *found->second;
            const std::string path = entries_.at(other.span.file).source.path;
            out.push_back(Diagnostic{declaration->span, DiagnosticSeverity::Error,
                                     "TESSERA_ANALYSIS_DUPLICATE_COMPONENT",
                                     "component '" + name + "' is also declared in " +
                                         (path.empty() ? "another file" : "'" + path + "'"),
                                     other.span, "the other declaration"});
        }
    }
    if (only) {
        std::erase_if(out, [&](const Diagnostic& d) { return d.span.file != *only; });
    }
    std::ranges::stable_sort(out, less);
    return out;
}

} // namespace tessera::compiler::analysis
