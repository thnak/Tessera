// SPDX-License-Identifier: MIT

#include "regenerate_source_file.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli::detail {

SourceFile::SourceFile(std::string file_path, std::string file_text, const jsx::Limits& limits,
                       const jsx::FrontEndOptions& options,
                       const services::ServicesManifest* services, bool defer_front_end)
    : path(std::move(file_path)),
      text(std::move(file_text)),
      parsed(jsx::parse_module(text, limits, options)),
      map(text) {
    if (parsed.root == nullptr || defer_front_end) {
        return;
    }
    finish(limits, options, services);
}

void SourceFile::reparse(const jsx::Limits& limits, const jsx::FrontEndOptions& options) {
    if (!finished_) {
        parsed = jsx::parse_module(text, limits, options);
    }
}

void SourceFile::finish(const jsx::Limits& limits, const jsx::FrontEndOptions& options,
                        const services::ServicesManifest* services) {
    if (finished_ || parsed.root == nullptr) {
        return;
    }
    finished_ = true;
    // The custom-hook expansion runs BETWEEN the parse and the analysis, which is the order the
    // spec requires (docs/specs/custom-hooks-v1.md section 4): the rules must see the expanded
    // component, not the hook call. With the switch off this is a no-op, so a project that uses no
    // custom hook is byte-identical to before.
    //
    // The sink is kept on the file rather than discarded because the expansion's own diagnostics
    // are part of the run's report, and because the call-site map it fills is what lets a later
    // diagnostic name the call site (section 8).
    expansion_sink = std::make_unique<jsx::DiagnosticSink>(map, limits);
    expansion = jsx::expand_custom_hooks(*parsed.root, map, options, *expansion_sink);
    rules::HookAllowlist allowlist;
    if (options.allowed_hooks != nullptr) {
        allowlist.allowed = options.allowed_hooks;
        allowlist.strict = options.hooks_strict;
    }
    analyzed =
        rules::analyze_module(*parsed.root, map, limits, nullptr, &expansion.call_sites, services,
                              options.allowed_hooks != nullptr ? &allowlist : nullptr);
}

bool SourceFile::parses() const {
    return parsed.root != nullptr && !parsed.has_errors();
}

lowering::ModuleSource SourceFile::module_source() const {
    return lowering::ModuleSource{path, parsed.root.get(), &analyzed, &map};
}

namespace {

bool finish_one(std::span<const std::unique_ptr<SourceFile>> sources, std::size_t index,
                const internal::ProjectIdentity& identity, const jsx::FrontEndOptions& options,
                const services::ServicesManifest* services, std::set<std::size_t>& visiting,
                std::size_t depth, std::size_t& too_deep) {
    SourceFile& file = *sources[index];
    // The hook allowlist governs the app's own sources; package sources are library code compiled
    // into the app, so an imported component's implementation hooks are not project calls (#1843).
    jsx::FrontEndOptions file_options = options;
    if (internal::is_package_source(identity, file.path)) {
        file_options.allowed_hooks = nullptr;
    }
    // A finished file (a shared import reached again) and a file already on the walk (a cycle)
    // finish without recursing, so neither is charged against the depth budget.
    if (file.finished() || !visiting.insert(index).second) {
        return true;
    }
    if (depth > kMaxImportChainDepth) {
        too_deep = index;
        return false;
    }
    if (file.parsed.root != nullptr) {
        // The imports bound to a declaring file, as (index, import specifier): the importer is
        // parsed again between the two loops, so nothing may point into the first parse.
        std::vector<std::pair<std::size_t, std::string>> bound;
        jsx::NamespaceTable namespaces;
        for (const jsx::ModuleItem& item : file.parsed.root->items) {
            if (item.kind != jsx::ItemKind::Import || item.side_effect) {
                continue;
            }
            const std::optional<std::string> target =
                internal::import_target(file.path, item.source, identity);
            if (!target) {
                continue;
            }
            const auto found =
                std::ranges::find_if(sources, [&](const std::unique_ptr<SourceFile>& other) {
                    return other->path == *target || other->path == internal::ts_variant(*target);
                });
            if (found == sources.end() || found->get() == &file) {
                continue;
            }
            const auto at = static_cast<std::size_t>(found - sources.begin());
            if (!finish_one(sources, at, identity, options, services, visiting, depth + 1,
                            too_deep)) {
                return false;
            }
            if ((*found)->parsed.root != nullptr) {
                jsx::collect_imported_namespaces(*file.parsed.root, *(*found)->parsed.root,
                                                 item.source, namespaces);
            }
            if ((*found)->finished() && (*found)->parsed.root != nullptr) {
                bound.emplace_back(at, item.source);
            }
        }
        if (!namespaces.empty()) {
            jsx::FrontEndOptions seeded = file_options;
            seeded.imported_namespaces = &namespaces;
            file.reparse(identity.limits, seeded);
        }
        if (file.parsed.root != nullptr) {
            for (const auto& [at, source] : bound) {
                jsx::import_stores(*file.parsed.root, *sources[at]->parsed.root, source);
                jsx::import_helpers(*file.parsed.root, *sources[at]->parsed.root, source);
                jsx::import_outlet_types(*file.parsed.root, *sources[at]->parsed.root, source);
                jsx::import_contexts(*file.parsed.root, *sources[at]->parsed.root, source);
            }
        }
    }
    file.finish(identity.limits, file_options, services);
    return true;
}

} // namespace

bool finish_sources(std::span<const std::unique_ptr<SourceFile>> sources,
                    const internal::ProjectIdentity& identity, const jsx::FrontEndOptions& options,
                    const services::ServicesManifest* services) {
    std::set<std::size_t> visiting;
    std::size_t too_deep = 0;
    for (std::size_t index = 0; index < sources.size(); ++index) {
        if (!finish_one(sources, index, identity, options, services, visiting, 0, too_deep)) {
            // Leave the diagnostic on the file rather than reporting here: the driver's own loop
            // over the analyses reports the first diagnostic of each file (regenerate.cpp), so the
            // runaway chain is a diagnostic there without the driver needing a new exit path.
            SourceFile& file = *sources[too_deep];
            file.analyzed.diagnostics.push_back(jsx::Diagnostic{
                "TESSERA_CG_IMPORT_CHAIN_TOO_DEEP",
                jsx::Severity::Error,
                "the import chain is deeper than the compiler follows; flatten the imports",
                file.map.resolve(jsx::Span{}),
                {},
                std::nullopt,
                file.path});
            return false;
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::cli::detail
