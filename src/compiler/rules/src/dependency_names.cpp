// SPDX-License-Identifier: MIT

// The reactive-name resolution behind both dependency rules: an effect's exact list
// (`effect_deps.cpp`) and a memo/callback's inferred set (`memo_deps.cpp`, issue #829). Kept in one
// translation unit so the two rules cannot drift on what counts as a reactive input.

#include "dependency_names.hpp"
#include "expr_walk.hpp"

#include <algorithm>

namespace tessera::compiler::rules {
namespace {

bool contains(const std::vector<std::string>& names, const std::string& name) {
    return std::find(names.begin(), names.end(), name) != names.end();
}

} // namespace

bool is_resource_read(const Context& ctx, std::string_view name) {
    const std::size_t dot = name.find('.');
    if (dot == std::string_view::npos) {
        return false;
    }
    const std::string_view field = name.substr(dot + 1);
    if (field != "status" && field != "data" && field != "error") {
        return false;
    }
    const Symbol* symbol = ctx.out.find(std::string(name.substr(0, dot)));
    return symbol != nullptr && symbol->kind == SymbolKind::Resource;
}

bool is_behavior_output(const Context& ctx, std::string_view name) {
    const std::size_t dot = name.find('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= name.size()) {
        return false;
    }
    const std::string_view base = name.substr(0, dot);
    const std::string_view field = name.substr(dot + 1);
    for (const BehaviorInfo& behavior : ctx.out.behaviors) {
        if (behavior.name != base) {
            continue;
        }
        return std::any_of(behavior.outputs.begin(), behavior.outputs.end(),
                           [&](const std::string& output) { return output == field; });
    }
    return false;
}

bool is_dependency_kind(SymbolKind kind) {
    return kind == SymbolKind::Prop || kind == SymbolKind::State ||
           kind == SymbolKind::AnimatedValue ||
           // A `useObservable` read is a value like state: an effect or memo that reads it lists it
           // (#1057), and the effect hashes the live value.
           kind == SymbolKind::Observable;
}

bool is_dependency(const Context& ctx, const Symbol& symbol) {
    if (symbol.kind != SymbolKind::Environment) {
        return is_dependency_kind(symbol.kind);
    }
    return std::any_of(
        ctx.out.environment.begin(), ctx.out.environment.end(), [&](const EnvironmentInfo& info) {
            return info.name == symbol.name &&
                   (info.provider == "media_query" || info.provider == "breakpoint" ||
                    info.provider == "theme" || info.provider == "reduced_motion");
        });
}

// Adds what a read of `name` requires. Locals are inlined by lowering (decision 8), so a read of
// a local requires what the local reads. `visiting` stops a local that mentions itself.
void add_required(const Context& ctx, const std::string& name, std::vector<std::string>& required,
                  std::vector<std::string>& visiting, bool resource_reads) {
    const std::string props_prefix = ctx.item.props_name + ".";
    if (!ctx.item.props_name.empty() && name.starts_with(props_prefix)) {
        if (!contains(required, name)) {
            required.push_back(name);
        }
        return;
    }
    if (resource_reads && is_resource_read(ctx, name)) {
        if (!contains(required, name)) {
            required.push_back(name);
        }
        return;
    }
    if (resource_reads && is_behavior_output(ctx, name)) {
        if (!contains(required, name)) {
            required.push_back(name);
        }
        return;
    }
    const Symbol* symbol = ctx.out.find(name);
    if (symbol == nullptr) {
        return;
    }
    if (is_dependency(ctx, *symbol)) {
        if (!contains(required, name)) {
            required.push_back(name);
        }
        return;
    }
    if (symbol->kind != SymbolKind::Local || symbol->statement == kNoStatement ||
        contains(visiting, name)) {
        return;
    }
    const auto& init = ctx.item.body[symbol->statement].init;
    if (!init) {
        return;
    }
    visiting.push_back(name);
    ReadOptions options;
    options.props_name = ctx.item.props_name;
    options.member_reads = resource_reads;
    for (const auto& read : collect_reads(*init, options)) {
        add_required(ctx, read.name, required, visiting, resource_reads);
    }
    visiting.pop_back();
}

std::vector<std::string> required_names(const Context& ctx, const jsx::Expr& body,
                                        bool resource_reads) {
    ReadOptions options;
    options.props_name = ctx.item.props_name;
    options.member_reads = resource_reads;
    std::vector<std::string> required;
    std::vector<std::string> visiting;
    for (const auto& read : collect_reads(body, options)) {
        add_required(ctx, read.name, required, visiting, resource_reads);
    }
    return required;
}

} // namespace tessera::compiler::rules
