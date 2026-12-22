// SPDX-License-Identifier: MIT

// Effect dependency arrays are exact (docs/specs/component-model-v1.md section 2): every prop,
// state variable or animated value the effect body reads is listed, and nothing else is.

#include "arrows_effects.hpp"
#include "dependency_names.hpp"
#include "reporter.hpp"

#include <algorithm>

namespace tessera::compiler::rules {
namespace {

using jsx::Expr;
using jsx::ExprKind;

bool contains(const std::vector<std::string>& names, const std::string& name) {
    return std::find(names.begin(), names.end(), name) != names.end();
}

std::string_view kind_text(SymbolKind kind) {
    switch (kind) {
    case SymbolKind::StateSetter:
        return "a state setter";
    case SymbolKind::Ref:
        return "a ref";
    case SymbolKind::Handler:
        return "a handler";
    case SymbolKind::Local:
        return "a local constant";
    case SymbolKind::PropsParam:
        return "the props object";
    default:
        break;
    }
    return "not a dependency";
}

// `current.id` where `current` is a `useObservable` binding.
bool is_observable_field(const Context& ctx, const std::string& name) {
    const std::size_t dot = name.find('.');
    const Symbol* base = dot == std::string::npos ? nullptr : ctx.out.find(name.substr(0, dot));
    if (base == nullptr || base->kind != SymbolKind::Observable) {
        return false;
    }
    // Only a record has fields: a scalar, list or optional observable is listed by its own name.
    for (const ObservableInfo& info : ctx.out.observables) {
        if (info.name == base->name) {
            return !(info.type == "string" || info.type == "int" || info.type == "float" ||
                     info.type == "double" || info.type == "bool" ||
                     info.type.starts_with("list<") || info.type.starts_with("optional<"));
        }
    }
    return false;
}

// A read of an observable record is covered when the effect lists one of its fields: the author
// narrowed the trigger to those fields on purpose.
bool covered_by_observable_field(const Context& ctx, const EffectInfo& effect,
                                 const std::string& read) {
    const Symbol* symbol = ctx.out.find(read);
    if (symbol == nullptr || symbol->kind != SymbolKind::Observable) {
        return false;
    }
    return std::any_of(effect.dependencies.begin(), effect.dependencies.end(),
                       [&](const std::string& dep) { return dep.starts_with(read + "."); });
}

// Checks each listed entry; fills `listed` with the valid names.
void check_listed(Context& ctx, EffectInfo& effect, const Expr& array,
                  const std::vector<std::string>& required) {
    for (const auto& element : array.operands) {
        // A resource field (`feed.status`, `feed.data`, `feed.error`) is the one dotted form.
        const bool member = element->kind == ExprKind::Member && element->operands.size() == 1 &&
                            element->operands[0] &&
                            element->operands[0]->kind == ExprKind::Identifier;
        if (element->kind != ExprKind::Identifier && !member) {
            ctx.error("TESSERA_REACT_EFFECT_DEPS",
                      "an effect dependency must be a plain name, not an expression", element->span,
                      "list the prop, state variable or animated value by name");
            continue;
        }
        const std::string name =
            member ? element->operands[0]->text + "." + element->text : element->text;
        effect.dependencies.push_back(name);
        if (member && is_observable_field(ctx, name)) {
            // `current.id` of a record observable (#1228): the effect re-runs when that field's
            // value changes, however many other fields the body reads. It is a dependency when
            // the body reads the observable at all.
            const std::string base = element->operands[0]->text;
            const auto first =
                std::find(effect.dependencies.begin(), effect.dependencies.end(), name);
            if (first != effect.dependencies.end() - 1) {
                ctx.error("TESSERA_REACT_EFFECT_DEPS", "`" + name + "` is listed twice",
                          element->span, "remove the duplicate");
            } else if (!contains(required, base)) {
                ctx.error("TESSERA_REACT_EFFECT_DEPS",
                          "`" + name + "` is listed but the effect body does not read `" + base +
                              "`",
                          element->span, "remove `" + name + "` from the dependency array");
            }
            continue;
        }
        if (member) {
            if (!is_resource_read(ctx, name) && !is_behavior_output(ctx, name)) {
                ctx.error("TESSERA_REACT_EFFECT_DEPS",
                          "`" + name +
                              "` is not a dependency; only `status`, `data` and `error` of a "
                              "`useResource` binding, an output of a behavior hook, or a field of "
                              "a `useObservable` record, can be listed with a dot",
                          element->span,
                          "list props, state variables, animated values, behavior outputs, "
                          "resource fields and observable fields only");
                continue;
            }
        }
        const Symbol* symbol = member ? nullptr : ctx.out.find(name);
        if (!member && (symbol == nullptr || !is_dependency_kind(symbol->kind))) {
            const std::string what = symbol == nullptr
                                         ? "is not declared in this component"
                                         : "is " + std::string(kind_text(symbol->kind));
            ctx.error("TESSERA_REACT_EFFECT_DEPS",
                      "`" + name + "` " + what + ", so it cannot be an effect dependency",
                      element->span, "list props, state variables and animated values only");
            continue;
        }
        const auto first = std::find(effect.dependencies.begin(), effect.dependencies.end(), name);
        if (first != effect.dependencies.end() - 1) {
            ctx.error("TESSERA_REACT_EFFECT_DEPS", "`" + name + "` is listed twice", element->span,
                      "remove the duplicate");
        } else if (!contains(required, name)) {
            ctx.error("TESSERA_REACT_EFFECT_DEPS",
                      "`" + name + "` is listed but the effect body does not read it",
                      element->span, "remove `" + name + "` from the dependency array");
        }
    }
}

// What the effect must list. The effect of `useTimeout` / `useInterval` is one call that runs the
// latest callback, so only its delay re-arms the timer.
std::vector<std::string> effect_reads(const Context& ctx, const Expr& body) {
    if (body.kind == ExprKind::Arrow && body.operands.size() == 1 && body.operands[0] &&
        arrow_detail::is_latest_timer_call(ctx, *body.operands[0]) &&
        body.operands[0]->operands.size() > 2 && body.operands[0]->operands[2]) {
        return required_names(ctx, *body.operands[0]->operands[2], true);
    }
    return required_names(ctx, body, true);
}

void check_effect(Context& ctx, EffectInfo& effect) {
    effect.reads = effect_reads(ctx, *effect.body);
    if (effect.on_error != nullptr) {
        for (const std::string& read : required_names(ctx, *effect.on_error, true)) {
            if (!contains(effect.reads, read)) {
                effect.reads.push_back(read);
            }
        }
    }
    if (effect.dependency_array == nullptr) {
        ctx.error("TESSERA_REACT_EFFECT_DEPS",
                  "`useEffect` needs a dependency array (V1 dependencies are exact)",
                  ctx.item.body[effect.statement].span, "add `[]`, or list what the effect reads");
        return;
    }
    const Expr& array = *effect.dependency_array;
    if (array.kind != ExprKind::Array) {
        ctx.error("TESSERA_REACT_EFFECT_DEPS",
                  "the effect dependencies must be an array literal of names", array.span,
                  "write `[a, b]`");
        return;
    }
    check_listed(ctx, effect, array, effect.reads);
    for (const auto& name : effect.reads) {
        if (contains(effect.dependencies, name) || covered_by_observable_field(ctx, effect, name)) {
            continue;
        }
        const bool props_member =
            !ctx.item.props_name.empty() && name.starts_with(ctx.item.props_name + ".");
        ctx.error("TESSERA_REACT_EFFECT_DEPS",
                  "the effect reads `" + name + "` but does not list it as a dependency",
                  array.span,
                  props_member ? "destructure the props parameter so the prop has a name to list"
                               : "add `" + name + "` to the dependency array");
    }
}

} // namespace

void check_effect_deps(Context& ctx) {
    for (auto& effect : ctx.out.effects) {
        check_effect(ctx, effect);
    }
}

} // namespace tessera::compiler::rules
