// SPDX-License-Identifier: MIT

#include "genui_compile.hpp"
#include "genui_css.hpp"
#include "genui_policy.hpp"
#include "genui_trust.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/library_components.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <span>
#include <unordered_set>
#include <utility>
#include <variant>

namespace tessera::genui_spike {
namespace {

namespace ids = tessera::compiler::ids;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

constexpr std::string_view kUserPath = "ui/Genui.tsx";

std::uint64_t now_of(const Clock& clock) {
    return clock ? clock() : 0;
}

bool is_relative(std::string_view specifier) {
    return specifier.rfind("./", 0) == 0 || specifier.rfind("../", 0) == 0;
}

std::string directory_of(std::string_view path) {
    const std::size_t slash = path.rfind('/');
    return slash == std::string_view::npos ? std::string() : std::string(path.substr(0, slash));
}

bool is_package_specifier(std::string_view specifier) {
    return specifier == PackageSources::kName || (specifier.size() > PackageSources::kName.size() &&
                                                  specifier.starts_with(PackageSources::kName) &&
                                                  specifier[PackageSources::kName.size()] == '/');
}

Diagnostic diag(std::string code, std::string stage, std::string detail) {
    return Diagnostic{std::move(code), std::move(stage), std::move(detail)};
}

std::string first_error(const std::vector<jsx::Diagnostic>& diagnostics) {
    for (const jsx::Diagnostic& d : diagnostics) {
        if (d.severity == jsx::Severity::Error) {
            return std::string(d.code) + ": " + d.message;
        }
    }
    return "an error without a message";
}

// One parsed, expanded and analysed file. Heap-allocated and never moved: the map views the text,
// the analysis views the parse tree, and a ModuleSource holds pointers to all three.
struct Unit {
    std::string path;
    bool package = false;
    jsx::ModuleParseResult parsed;
    std::unique_ptr<jsx::SourceMap> map;
    jsx::ExpansionMetrics expansion;
    rules::AnalyzedModule analyzed;
};

class Walk {
public:
    Walk(const PackageSources& package, const CompileOptions& options, const SandboxLimits& limits,
         StageTimes& times)
        : package_(package),
          options_(options),
          policy_(policy_for(options.profile)),
          limits_(limits),
          times_(times) {
        jsx_limits_.max_file_bytes = limits_.max_source_bytes;
        jsx_limits_.max_tokens = limits_.max_tokens;
        jsx_limits_.max_nesting_depth = limits_.max_nesting_depth;
        jsx_limits_.max_components = limits_.max_components;
        // Generated code never reaches the network (ADR-122): no base is declared, so every
        // `fetch` chain is rejected.
        if (options_.grant != nullptr) {
            services_ = *options_.grant;
        }
        services_.fetch_bases.emplace();
    }

    bool run(std::string_view source) {
        return visit(std::string(kUserPath), source, false) != nullptr;
    }
    [[nodiscard]] const std::optional<Diagnostic>& error() const noexcept {
        return error_;
    }
    [[nodiscard]] const std::vector<std::unique_ptr<Unit>>& units() const noexcept {
        return units_;
    }

private:
    void fail(Diagnostic d) {
        if (!error_) {
            error_ = std::move(d);
        }
    }

    // The imports a model may write: the built-in modules, the allowed package components, and
    // (ADR-140 section 3.4) the other units the host staged for this origin.
    bool admit_import(const jsx::ModuleItem& item) {
        if (item.side_effect || !item.css_module_binding.empty()) {
            fail(diag("GENUI_IMPORT_DENIED", "policy",
                      "a stylesheet import is not allowed in generated source"));
            return false;
        }
        if (is_relative(item.source)) {
            if (!options_.policy.allow_units || options_.units == nullptr) {
                fail(diag("GENUI_IMPORT_DENIED", "policy",
                          "relative import `" + item.source + "` is not allowed"));
                return false;
            }
            return true;
        }
        const Policy& policy = options_.policy;
        if (std::ranges::find(policy.modules, item.source) != policy.modules.end()) {
            return true;
        }
        if (policy.allow_package && is_package_specifier(item.source)) {
            if (!policy.components.empty()) {
                for (const jsx::ImportName& name : item.names) {
                    if (std::ranges::find(policy.components, std::string(name.name)) ==
                        policy.components.end()) {
                        fail(diag("GENUI_COMPONENT_DENIED", "policy",
                                  "component `" + std::string(name.name) +
                                      "` is not on the allow list"));
                        return false;
                    }
                }
            }
            // ADR-140 section 4/6: the build-generated registry is the untrusted profile's allow
            // list. A component neither registered nor declared by the unit is a named error, never
            // a fallback to lowering the package source.
            if (policy_.registry_allow_list) {
                for (const jsx::ImportName& name : item.names) {
                    if (name.type_only) {
                        continue;
                    }
                    if (lowering::find_library_component(name.name) == nullptr) {
                        fail(diag("GENUI_COMPONENT_UNREGISTERED", "policy",
                                  "component `" + std::string(name.name) +
                                      "` is not a compiled component of `" +
                                      std::string(PackageSources::kName) +
                                      "`; the untrusted profile allows only the registry"));
                        return false;
                    }
                }
            }
            return true;
        }
        fail(diag("GENUI_IMPORT_DENIED", "policy", "import `" + item.source + "` is not allowed"));
        return false;
    }

    // Removes `path` from the recursion stack on every exit, including a failed parse, so a later
    // import of the same unit reports its own problem instead of a phantom cycle.
    struct ActiveGuard {
        std::unordered_set<std::string>& active;
        std::vector<std::string>& stack;
        std::string path;
        ~ActiveGuard() {
            active.erase(path);
            stack.pop_back();
        }
    };

    std::string cycle_detail(const std::string& path) const {
        std::string chain;
        for (const std::string& entry : stack_) {
            if (!chain.empty()) {
                chain += " -> ";
            }
            chain += entry;
        }
        chain += " -> " + path;
        return chain;
    }

    Unit* visit(const std::string& path, std::string_view text, bool is_package) {
        // ADR-140 section 3.4: the import graph is checked before lowering. A unit that is still
        // being visited is a cycle, which is a diagnostic rather than a repeated or dropped unit.
        if (active_.contains(path)) {
            fail(diag("GENUI_IMPORT_CYCLE", "policy",
                      "the unit import graph contains a cycle: " + cycle_detail(path)));
            return nullptr;
        }
        if (const auto known = by_path_.find(path); known != by_path_.end()) {
            return known->second;
        }
        if (!is_package) {
            // The graph bound applies to the host-resolved units only. Package sources are staged
            // by the host under their own budget and are parsed as package files.
            const SandboxLimits& sandbox = limits_;
            if (sandbox.max_unit_files != 0 && ++unit_files_ > sandbox.max_unit_files) {
                fail(diag("GENUI_LIMIT_GRAPH_FILES", "limits",
                          std::to_string(unit_files_) + " unit sources exceed the " +
                              std::to_string(sandbox.max_unit_files) + " file limit"));
                return nullptr;
            }
            unit_bytes_ += text.size();
            if (sandbox.max_unit_graph_bytes != 0 && unit_bytes_ > sandbox.max_unit_graph_bytes) {
                fail(diag("GENUI_LIMIT_GRAPH_BYTES", "limits",
                          std::to_string(unit_bytes_) + " unit source bytes exceed the " +
                              std::to_string(sandbox.max_unit_graph_bytes) + " byte limit"));
                return nullptr;
            }
        }
        active_.insert(path);
        stack_.push_back(path);
        ActiveGuard guard{active_, stack_, path};
        auto unit = std::make_unique<Unit>();
        unit->path = path;
        unit->package = is_package;
        std::uint64_t& parse_ns = is_package ? times_.package_parse_ns : times_.parse_ns;
        std::uint64_t& analyze_ns = is_package ? times_.package_analyze_ns : times_.analyze_ns;
        if (is_package) {
            ++times_.package_files;
            times_.package_bytes += text.size();
        }
        const jsx::Limits limits = is_package ? jsx::Limits{} : jsx_limits_;

        std::uint64_t t0 = now_of(options_.clock);
        unit->parsed = jsx::parse_module(text, limits);
        parse_ns += now_of(options_.clock) - t0;
        if (unit->parsed.root == nullptr || unit->parsed.has_errors()) {
            fail(diag("GENUI_PARSE", "parse", path + ": " + first_error(unit->parsed.diagnostics)));
            return nullptr;
        }
        t0 = now_of(options_.clock);
        unit->map = std::make_unique<jsx::SourceMap>(text);
        jsx::DiagnosticSink sink(*unit->map, limits);
        unit->expansion =
            jsx::expand_custom_hooks(*unit->parsed.root, *unit->map, jsx::FrontEndOptions{}, sink);
        for (const jsx::Diagnostic& d : sink.diagnostics()) {
            if (d.severity == jsx::Severity::Error) {
                fail(diag("GENUI_ANALYZE", "analyze",
                          path + ": " + std::string(d.code) + ": " + d.message));
                return nullptr;
            }
        }
        unit->analyzed = rules::analyze_module(*unit->parsed.root, *unit->map, limits, nullptr,
                                               &unit->expansion.call_sites, &services_);
        analyze_ns += now_of(options_.clock) - t0;
        if (unit->analyzed.has_errors()) {
            // A network call nothing consumes is the analyzer's TESSERA_JSX_ASYNC_UNCONSUMED
            // (ADR-124 decision 13); the sandbox keeps its policy code for it and reports it before
            // any other analyzer error, as its own scan did.
            for (const jsx::Diagnostic& d : unit->analyzed.diagnostics) {
                if (d.severity == jsx::Severity::Error &&
                    d.code == "TESSERA_JSX_ASYNC_UNCONSUMED") {
                    fail(diag("GENUI_NETWORK_UNCONSUMED", "policy",
                              path + ": " + std::string(d.code) + ": " + d.message));
                    return nullptr;
                }
            }
            fail(diag("GENUI_ANALYZE", "analyze",
                      path + ": " + first_error(unit->analyzed.diagnostics)));
            return nullptr;
        }

        // Collect the imports before the unit is stored, then walk them.
        struct Edge {
            std::string source;
        };
        std::vector<Edge> edges;
        for (const jsx::ModuleItem& item : unit->parsed.root->items) {
            if ((item.kind != jsx::ItemKind::Import && item.kind != jsx::ItemKind::ReExport) ||
                item.source.empty()) {
                continue;
            }
            if (!is_package && !admit_import(item)) {
                return nullptr;
            }
            edges.push_back(Edge{item.source});
        }
        Unit* raw = unit.get();
        by_path_.emplace(path, raw);
        units_.push_back(std::move(unit));
        for (const Edge& edge : edges) {
            // ADR-140 section 4: under the untrusted profile a package component comes from the
            // build-generated registry, never from its TSX. Skipping the walk here is what keeps
            // `times_.package_files` zero and the package sources out of the lowering input.
            if (!policy_.package_sources && is_package_specifier(edge.source)) {
                continue;
            }
            std::string key;
            if (is_relative(edge.source)) {
                key = lowering::join_project_path(directory_of(path), edge.source);
                const std::string unit_path = key + ".tsx";
                if (!is_package) {
                    // ADR-140 section 3.4: another unit of the same origin, from the set the host
                    // staged. A path outside that set is a diagnostic before lowering.
                    const std::string* text_of =
                        options_.units != nullptr ? options_.units->find(unit_path) : nullptr;
                    if (text_of == nullptr) {
                        fail(diag("GENUI_IMPORT_UNRESOLVED", "policy",
                                  "unit import `" + edge.source + "` (`" + unit_path +
                                      "`) is not one of the sources the host staged"));
                        return nullptr;
                    }
                    if (visit(unit_path, *text_of, false) == nullptr) {
                        return nullptr;
                    }
                    continue;
                }
            } else if (is_package_specifier(edge.source) &&
                       edge.source.size() > PackageSources::kName.size()) {
                key = std::string(PackageSources::kRoot) + "/" +
                      edge.source.substr(PackageSources::kName.size() + 1);
            } else {
                continue; // `tessera`, `react`, or a bare package the lowering reports
            }
            const std::string* text_of = package_.find(key + ".tsx");
            if (text_of == nullptr) {
                // The lowering reports an unresolved import with its span; nothing to walk here.
                continue;
            }
            if (visit(key + ".tsx", *text_of, true) == nullptr) {
                return nullptr;
            }
        }
        return raw;
    }

    const PackageSources& package_;
    const CompileOptions& options_;
    // The profile row this compile runs under, and the budget after the profile ceiling clamps the
    // host's request (ADR-140 section 6). Both are fixed for the whole walk.
    TrustPolicy policy_;
    SandboxLimits limits_;
    StageTimes& times_;
    jsx::Limits jsx_limits_;
    // The granted services with no `fetch` base; the analyses point into it.
    compiler::services::ServicesManifest services_;
    std::map<std::string, Unit*> by_path_;
    std::vector<std::unique_ptr<Unit>> units_;
    // ADR-140 section 3.4: the recursion stack that turns a revisit into a cycle diagnostic, and
    // the graph's own file and byte counters, checked before lowering.
    std::unordered_set<std::string> active_;
    std::vector<std::string> stack_;
    std::size_t unit_files_ = 0;
    std::size_t unit_bytes_ = 0;
    std::optional<Diagnostic> error_;
};

} // namespace

std::expected<std::shared_ptr<const CompiledUnit>, Diagnostic>
compile(std::string_view source, const PackageSources& package, const CompileOptions& options) {
    // ADR-140 section 6: the profile is chosen here and clamped here. `limits` is the host's
    // request tightened to the profile ceiling, so an untrusted host cannot widen the budgets by
    // passing larger numbers, and the effective budget rides on the immutable compiled unit.
    const TrustPolicy policy = policy_for(options.profile);
    const SandboxLimits limits = tighten(options.limits, policy.limits);
    if (source.size() > limits.max_source_bytes) {
        return std::unexpected(diag("GENUI_LIMIT_SOURCE_BYTES", "limits",
                                    std::to_string(source.size()) + " bytes exceed the " +
                                        std::to_string(limits.max_source_bytes) + " byte limit"));
    }
    auto unit = std::make_shared<CompiledUnit>();
    unit->source_bytes = source.size();
    unit->profile = options.profile;
    unit->limits = limits;
    if (!options.stylesheet.empty()) {
        auto prepared = prepare_unit_stylesheet(options.stylesheet, limits, options.profile);
        if (!prepared) {
            return std::unexpected(std::move(prepared.error()));
        }
        unit->stylesheet = std::move(*prepared);
    }
    StageTimes& times = unit->times;
    const std::uint64_t started = now_of(options.clock);
    const auto over_time = [&](std::string_view stage) -> std::optional<Diagnostic> {
        if (options.clock && limits.max_stage_ns != 0 &&
            now_of(options.clock) - started > limits.max_stage_ns) {
            return diag("GENUI_LIMIT_TIME", std::string(stage),
                        "the compile exceeded its time limit");
        }
        return std::nullopt;
    };

    Walk walk(package, options, limits, times);
    if (!walk.run(source)) {
        return std::unexpected(
            walk.error().value_or(diag("GENUI_PARSE", "parse", "unknown failure")));
    }
    if (auto late = over_time("analyze")) {
        return std::unexpected(*late);
    }

    std::vector<lowering::ModuleSource> sources;
    sources.reserve(walk.units().size());
    for (const std::unique_ptr<Unit>& u : walk.units()) {
        // ADR-122 decision 4: every source of the unit may call the sandbox's `onAction`; the flag
        // is the sandbox's, not the language tier's (docs/design/genui-spike.md section 10.4).
        sources.push_back(lowering::ModuleSource{u->path, u->parsed.root.get(), &u->analyzed,
                                                 u->map.get(), true});
    }
    const std::array<lowering::PackageRoot, 1> roots{
        {{PackageSources::kName, PackageSources::kRoot}}};
    std::uint64_t t0 = now_of(options.clock);
    auto lowered = lowering::lower_project(std::span<const lowering::ModuleSource>(sources),
                                           "genui", std::span<const lowering::PackageRoot>(roots),
                                           std::span<const lowering::StylesheetFile>());
    times.lower_ns = now_of(options.clock) - t0;
    if (!lowered) {
        std::string detail = "the source does not lower";
        if (!lowered.error().empty()) {
            const jsx::Diagnostic& first = lowered.error().front();
            detail += ": " + std::string(first.code) + ": " + first.message;
            if (!first.file.empty()) {
                detail += " (" + first.file + ":" + std::to_string(first.span.start.line) + ":" +
                          std::to_string(first.span.start.column) + ")";
            }
        }
        return std::unexpected(diag("GENUI_LOWER", "lower", std::move(detail)));
    }
    if (auto late = over_time("lower")) {
        return std::unexpected(*late);
    }
    unit->module.name = lowered->name;
    unit->module.components = std::move(lowered->components);
    unit->module.bindings = std::move(lowered->bindings);
    unit->module.stylesheets = std::move(lowered->stylesheets);
    unit->module.stores = std::move(lowered->stores);
    unit->module.types = std::move(lowered->types);
    unit->module.dynamic_features = std::move(lowered->dynamic_features);

    for (const ir::Component& component : unit->module.components) {
        if (component.source.file != kUserPath) {
            continue;
        }
        if (auto url = external_url_in(component.root)) {
            // ADR-140 section 6: an untrusted unit reaches no origin without a grant; a trusted
            // unit follows the app's network policy, and this host's policy resolves no external
            // URL.
            return std::unexpected(
                diag("GENUI_URL_DENIED", "policy",
                     "an external URL attribute is not allowed: " + *url +
                         (policy.network == NetworkAccess::Denied
                              ? " (untrusted profile: no network URLs without a grant)"
                              : " (the app's network policy denies external URL attributes)")));
        }
    }

    t0 = now_of(options.clock);
    if (auto assigned = ids::assign_identity(unit->module, options.salt); !assigned) {
        return std::unexpected(diag("GENUI_IDENTITY", "identity", assigned.error().message));
    }
    times.identity_ns = now_of(options.clock) - t0;

    bool found = false;
    for (std::size_t index = 0; index < unit->module.components.size(); ++index) {
        const ir::Component& candidate = unit->module.components[index];
        if (candidate.source.file != kUserPath) {
            continue;
        }
        if (options.component.empty() || candidate.name == options.component) {
            unit->component = index;
            found = true;
            break;
        }
    }
    if (!found) {
        return std::unexpected(
            diag("GENUI_NO_COMPONENT", "lower", "the source declares no such component"));
    }
    unit->ir_nodes = count_ir_nodes(unit->module);
    return std::shared_ptr<const CompiledUnit>(std::move(unit));
}

} // namespace tessera::genui_spike
