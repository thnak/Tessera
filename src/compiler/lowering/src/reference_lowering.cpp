// SPDX-License-Identifier: MIT

// Reference lowering: identifiers and member chains become IR ref ids through NameResolver
// (docs/design/jsx-ir-lowering.md section 9, slice 5; docs/specs/ir-v1.md section 4). A `const`
// local is inlined instead (decision 8).

#include "expression_lowering_internal.hpp"
#include "record_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kUnsupported = "TESSERA_IR_UNSUPPORTED";
constexpr std::string_view kUnresolved = "TESSERA_IR_UNRESOLVED";
constexpr std::string_view kMalformed = "TESSERA_IR_MALFORMED";
constexpr std::string_view kLocalCycle = "TESSERA_IR_LOCAL_CYCLE";

enum class ChainStatus : std::uint8_t {
    Ok,
    Index,       // `a[i]`: no IR form outside the list loop
    Malformed,   // a missing name or operand
    Unsupported, // a member base that cannot become a ref id (a call, a literal, ...)
};

ChainStatus append_chain(const jsx::Expr& expr, std::string& out) {
    switch (expr.kind) {
    case jsx::ExprKind::Identifier:
        if (expr.text.empty()) {
            return ChainStatus::Malformed;
        }
        if (!out.empty()) {
            out += '.';
        }
        out += expr.text;
        return ChainStatus::Ok;
    case jsx::ExprKind::Member:
        if (expr.text == "[]") {
            return ChainStatus::Index;
        }
        if (expr.text.empty() || expr.operands.size() != 1 || !expr.operands[0]) {
            return ChainStatus::Malformed;
        }
        {
            const ChainStatus status = append_chain(*expr.operands[0], out);
            if (status != ChainStatus::Ok) {
                return status;
            }
        }
        out += '.';
        out += expr.text;
        return ChainStatus::Ok;
    default:
        return ChainStatus::Unsupported;
    }
}

// Appends `.field` to a lowered reference. A local's initializer must lower to a ref for a field to
// be readable from it (`const { state } = io;` reads `io.state`); anything else has no dotted IR
// form, so it is reported rather than silently dropped.
ir::ExprPtr append_field(LoweringState& state, ir::ExprPtr base, std::string_view field,
                         std::string_view name, jsx::Span span) {
    if (field.empty()) {
        return base;
    }
    if (base->kind != ir::ExprKind::Ref) {
        if (state.context.tier == jsx::Tier::Interpreted) {
            // ADR-140 section 3.3 (#1798): a dynamic object read after a call or literal is
            // `indexGet` (total over records, maps and JSON objects).
            std::string_view rest = field;
            while (!rest.empty()) {
                const std::size_t dot = rest.find('.');
                const std::string_view segment = rest.substr(0, dot);
                std::vector<ir::ExprPtr> args;
                args.push_back(std::move(base));
                args.push_back(ir::make_literal(std::string(segment)));
                base = ir::make_call("indexGet", std::move(args));
                rest = dot == std::string_view::npos ? std::string_view() : rest.substr(dot + 1);
            }
            return base;
        }
        fail(state, kUnsupported,
             "`" + std::string(name) +
                 "` reads a field of a local whose initializer is not a reference, so it has no "
                 "dotted IR form (jsx-subset-v1.md section 8.2)",
             span, "write the field access on the initializer instead");
        return nullptr;
    }
    base->id += '.';
    base->id += field;
    return base;
}

// An array of object literals has an IR form only as rows of a declared record, so the constant
// names its type (`const TABS: Tab[] = [...]`). Nullopt for any other initializer.
std::optional<ir::ExprPtr> inline_record_rows(LoweringState& state, const NameResolver& resolver,
                                              std::string_view name, const jsx::Expr& initializer) {
    if (initializer.kind != jsx::ExprKind::Array ||
        !std::ranges::any_of(initializer.operands, [](const jsx::ExprPtr& element) {
            return element && element->kind == jsx::ExprKind::Object;
        })) {
        return std::nullopt;
    }
    const std::optional<std::string> type = resolver.declared_type(name);
    const std::string_view element = type && type->starts_with("list<") && type->ends_with(">")
                                         ? std::string_view(*type).substr(5, type->size() - 6)
                                         : std::string_view();
    const ir::RecordType* record = nullptr;
    if (state.context.records != nullptr) {
        for (const ir::RecordType& candidate : *state.context.records) {
            record = candidate.name == element ? &candidate : record;
        }
    }
    if (record == nullptr) {
        fail(state, kUnsupported,
             "the rows of `" + std::string(name) + "` need a declared record type",
             initializer.span,
             "annotate it: `const " + std::string(name) +
                 ": Row[] = [...]` with `type Row = { ... }`");
        return ir::ExprPtr{};
    }
    std::vector<ir::ExprPtr> rows;
    rows.reserve(initializer.operands.size());
    for (const jsx::ExprPtr& row : initializer.operands) {
        RecordLoweringState record_state{state.context.source_map, state.context.file, std::nullopt,
                                         nullptr, &resolver};
        ir::ExprPtr value =
            row && row->kind == jsx::ExprKind::Object
                ? lower_record_value(record_state, *row, *record, *state.context.records)
                : nullptr;
        if (!value) {
            if (record_state.error) {
                state.error = std::move(record_state.error);
            } else {
                fail(state, kUnsupported, "every row of `" + std::string(name) + "` is an object",
                     initializer.span);
            }
            return ir::ExprPtr{};
        }
        rows.push_back(std::move(value));
    }
    return ir::make_array(std::move(rows));
}

// Decision 8: a `const` local is inlined at each use, so the initializer is lowered in place. The
// visiting stack catches `const a = a;` and a longer cycle (`const a = b; const b = a;`) before the
// recursion runs out of stack, and reports a named code instead of crashing.
ir::ExprPtr inline_local(LoweringState& state, std::string_view name, jsx::Span span) {
    const NameResolver* resolver = resolver_of(state);
    if (resolver == nullptr) {
        return nullptr;
    }
    const std::optional<LocalBinding> binding = resolver->local_binding(name);
    if (!binding || binding->initializer == nullptr) {
        return nullptr;
    }
    for (const jsx::Expr* active : state.inlining) {
        if (active == binding->initializer) {
            fail(state, kLocalCycle,
                 "local `" + std::string(name) +
                     "` is defined in terms of itself, so it cannot be inlined (decision 8)",
                 span, "write the value directly instead of a self-referential `const`");
            return nullptr;
        }
    }
    state.inlining.push_back(binding->initializer);
    std::optional<ir::ExprPtr> rows =
        inline_record_rows(state, *resolver, name, *binding->initializer);
    ir::ExprPtr lowered = rows ? std::move(*rows) : lower_expr(state, *binding->initializer);
    state.inlining.pop_back();
    if (!lowered) {
        return nullptr;
    }
    if (binding->index) {
        // ADR-140 section 3.3 (#1798): `const [a, b] = list` reads `indexGet(list, i)`.
        std::vector<ir::ExprPtr> index_args;
        index_args.push_back(std::move(lowered));
        index_args.push_back(ir::make_literal(static_cast<std::int64_t>(*binding->index)));
        lowered = ir::make_call("indexGet", std::move(index_args));
    }
    return append_field(state, std::move(lowered), binding->field, name, span);
}

ir::ExprPtr resolve_name(LoweringState& state, std::string_view name, jsx::Span span) {
    // ADR-066 item 3: a name a nested expression scope binds (a `filter` predicate's item) resolves
    // to itself, exactly as a handler parameter does. It is checked first so it shadows an outer
    // declaration of the same spelling.
    const std::size_t dot = name.find('.');
    const std::string_view base = dot == std::string_view::npos ? name : name.substr(0, dot);
    for (auto binding = state.patterns.rbegin(); binding != state.patterns.rend(); ++binding) {
        if (binding->name != base) {
            continue;
        }
        ir::ExprPtr value = ir::make_ref(binding->param);
        for (const jsx::PatternStep& step : binding->path) {
            std::vector<ir::ExprPtr> step_args;
            step_args.push_back(std::move(value));
            step_args.push_back(step.is_index
                                    ? ir::make_literal(static_cast<std::int64_t>(step.index))
                                    : ir::make_literal(step.field));
            value = ir::make_call("indexGet", std::move(step_args));
        }
        const std::string_view rest =
            dot == std::string_view::npos ? std::string_view() : name.substr(dot + 1);
        return append_field(state, std::move(value), rest, name, span);
    }
    for (const std::string& bound : state.scope) {
        if (bound == base) {
            return ir::make_ref(std::string(name));
        }
    }
    const NameResolver* resolver = resolver_of(state);
    // ADR-140 section 3.3 (#1798): an inline handler parameter bound through an array pattern
    // (`([a, b]) => ...`) has no dotted id; read it as an `indexGet` chain over the hidden
    // action-local, then append any member chain written after the local.
    if (resolver != nullptr) {
        if (const std::optional<PatternAccess> access = resolver->pattern_access(base)) {
            ir::ExprPtr value = ir::make_ref(access->base);
            for (const PatternAccessStep& step : access->path) {
                std::vector<ir::ExprPtr> step_args;
                step_args.push_back(std::move(value));
                step_args.push_back(step.index
                                        ? ir::make_literal(static_cast<std::int64_t>(step.position))
                                        : ir::make_literal(step.field));
                value = ir::make_call("indexGet", std::move(step_args));
            }
            const std::string_view rest =
                dot == std::string_view::npos ? std::string_view() : name.substr(dot + 1);
            return append_field(state, std::move(value), rest, name, span);
        }
    }
    if (resolver == nullptr) {
        // A helper or component value stays reachable without a component resolver.
        const std::size_t dot2 = name.find('.');
        const std::string_view helper_name =
            dot2 == std::string_view::npos ? name : name.substr(0, dot2);
        if (state.context.tier == jsx::Tier::Interpreted && dot2 == std::string_view::npos) {
            for (const std::string& active : state.function_stack) {
                if (active == helper_name) {
                    return ir::make_ref(std::string(name));
                }
            }
            if (state.context.functions != nullptr) {
                for (const FunctionBinding& function : *state.context.functions) {
                    if (function.name == helper_name && function.body != nullptr) {
                        return lower_helper_function(state, function);
                    }
                }
            }
            for (const ComponentRef& component : state.context.component_refs) {
                if (component.name == helper_name) {
                    return ir::make_component_ref(component.id);
                }
            }
        }
        fail(state, kUnresolved,
             "`" + std::string(name) +
                 "` cannot be resolved: no name resolver is configured for this expression",
             span);
        return nullptr;
    }
    std::optional<std::string> id = resolver->resolve(name);
    if (!id || id->empty()) {
        // A name a nested expression scope binds (`state.scope`, checked above) shadows a `const`
        // local of the same spelling, exactly as a handler parameter does in `local_binding`: it
        // resolves to itself, so it must not inline the outer initializer. The resolver's own
        // locals never reach this branch (they answer `resolve` first), so this only fires for a
        // name this state bound around the expression.
        for (const std::string& bound : state.scope) {
            if (bound == base) {
                return ir::make_ref(std::string(name));
            }
        }
        // ADR-140 section 3.1 (#1797): inside a named function value, its own name resolves to
        // the enclosing lambda (bound by the evaluator when the function runs), before a const
        // local of the same spelling is inlined.
        if (state.context.tier == jsx::Tier::Interpreted && dot == std::string_view::npos &&
            std::find(state.function_stack.begin(), state.function_stack.end(), name) !=
                state.function_stack.end()) {
            return ir::make_ref(std::string(name));
        }
        // Not a prop, state, ref or animated value: it may still be a `const` local, which the IR
        // inlines instead of referencing (decision 8).
        if (ir::ExprPtr inlined = inline_local(state, name, span)) {
            return inlined;
        }
        if (state.error) {
            return nullptr; // the initializer reported its own diagnostic
        }
        // ADR-140 section 3.1/3.2 (#1797): a module helper or component declaration used as a
        // value in the interpreted tier.
        if (state.context.tier == jsx::Tier::Interpreted && dot == std::string_view::npos) {
            if (state.context.functions != nullptr) {
                for (const FunctionBinding& function : *state.context.functions) {
                    if (function.name == name && function.body != nullptr) {
                        return lower_helper_function(state, function);
                    }
                }
            }
            for (const ComponentRef& component : state.context.component_refs) {
                if (component.name == name) {
                    return ir::make_component_ref(component.id);
                }
            }
        }
        fail(state, kUnresolved,
             "`" + std::string(name) +
                 "` is not a prop, state, ref, animated value or local; the type and hook passes "
                 "that supply those names are not implemented yet (slice 4)",
             span);
        return nullptr;
    }
    return ir::make_ref(std::move(*id));
}

} // namespace

// The dotted source chain of an identifier/member expression (`a.b.c`), or empty when the
// expression is not one. Shared with call lowering, which classifies a method receiver by the
// chain exactly as reference lowering resolves it, so the two never read a chain differently.
std::string reference_chain(const jsx::Expr& expr) {
    std::string chain;
    if (append_chain(expr, chain) != ChainStatus::Ok) {
        return {};
    }
    return chain;
}

ir::ExprPtr lower_reference(LoweringState& state, const jsx::Expr& expr) {
    // Issue #1527 (ADR-110): a `useRef` has no `.current` - the ref IS the node. Reading
    // `r.current` (the React habit) in a pure expression, a handler preview or an effect body
    // gets this named rejection instead of the generic unresolved/member-access fallthroughs,
    // pointing at the direct ref ops that replace it. A useRef name resolves to a `ref::` id
    // (component_names.cpp), which is how the resolver marks it here; a shadowed local or a
    // scope-bound name never resolves that way, so those keep their ordinary meaning.
    if (expr.kind == jsx::ExprKind::Member && expr.text == "current" && expr.operands.size() == 1 &&
        expr.operands[0] && expr.operands[0]->kind == jsx::ExprKind::Identifier) {
        const std::string& base_name = expr.operands[0]->text;
        const NameResolver* resolver = resolver_of(state);
        const std::optional<std::string> resolved =
            resolver != nullptr ? resolver->resolve(base_name) : std::nullopt;
        if (resolved && resolved->starts_with("ref::")) {
            fail(state, kUnsupported,
                 "`" + base_name +
                     "` is a `useRef` and has no `.current`: the ref is the node itself",
                 expr.span,
                 "call the ref op directly: `" + base_name + ".focus()`, `" + base_name +
                     ".blur()`, `" + base_name + ".scrollIntoView()` or `" + base_name +
                     ".scrollTo(x, y)`");
            return nullptr;
        }
    }
    // ADR-066 item 3: `list.length` is the `length(list)` pure function, not a field read. The
    // property has no IR form of its own; the function already exists and is total, so the two
    // spellings lower to one node.
    if (expr.kind == jsx::ExprKind::Member && expr.text == "length" && expr.operands.size() == 1 &&
        expr.operands[0]) {
        ir::ExprPtr base = lower_expr(state, *expr.operands[0]);
        if (!base) {
            return nullptr;
        }
        std::vector<ir::ExprPtr> args;
        args.push_back(std::move(base));
        return ir::make_call("length", std::move(args));
    }
    // Issue #1533: `map.size` and `set.size` (a set is a list) are the count of the collection.
    // Only a reference declared as a map or a list is read this way, so a record field named
    // `size` keeps its meaning.
    if (expr.kind == jsx::ExprKind::Member && expr.text == "size" && expr.operands.size() == 1 &&
        expr.operands[0]) {
        const jsx::Expr& receiver = *expr.operands[0];
        const NameResolver* resolver = resolver_of(state);
        const std::string base_chain = reference_chain(receiver);
        const std::optional<std::string> type = resolver != nullptr && !base_chain.empty()
                                                    ? resolver->declared_type(base_chain)
                                                    : std::nullopt;
        if (type && (type->starts_with("map<") || type->starts_with("list<"))) {
            ir::ExprPtr base = lower_expr(state, receiver);
            if (!base) {
                return nullptr;
            }
            base = wrap_map_loop_source(receiver, std::move(base), *resolver);
            std::vector<ir::ExprPtr> args;
            args.push_back(std::move(base));
            return ir::make_call("length", std::move(args));
        }
    }
    std::string chain;
    const ChainStatus status = append_chain(expr, chain);
    // Issue #1610 (ADR-134): `list[i]` (and a member path over it) is a list read, and
    // `record[key]` over a map the map read of ADR-111 item 4; the receiver's type decides.
    if (status == ChainStatus::Index) {
        std::string path;
        if (index_read_base(expr, path) == nullptr) {
            fail(state, kUnsupported,
                 "this indexing form has no IR expression (jsx-subset-v1.md section 8.2)",
                 expr.span, "index a list or a map: `list[i]`, `list[i].field`");
            return nullptr;
        }
        return lower_index_read(state, expr, nullptr);
    }
    if (status == ChainStatus::Malformed) {
        fail(state, kMalformed, "a reference is missing a name or an operand", expr.span);
        return nullptr;
    }
    if (status != ChainStatus::Ok) {
        // ADR-140 section 3.3 (#1798): a member read whose base is not a dotted reference (a call
        // result, a literal, an optional chain) is the total dynamic read `indexGet` in the
        // interpreted tier.
        if (state.context.tier == jsx::Tier::Interpreted && expr.kind == jsx::ExprKind::Member &&
            expr.text != "[]" && expr.operands.size() == 1 && expr.operands[0]) {
            ir::ExprPtr base = lower_expr(state, *expr.operands[0]);
            if (!base) {
                return nullptr;
            }
            std::vector<ir::ExprPtr> args;
            args.push_back(std::move(base));
            args.push_back(ir::make_literal(expr.text));
            return ir::make_call("indexGet", std::move(args));
        }
        fail(state, kUnsupported,
             "member access is an IR ref only on a prop object, a record-typed state or a loop "
             "item (jsx-subset-v1.md section 8.2)",
             expr.span);
        return nullptr;
    }
    return resolve_name(state, chain, expr.span);
}

} // namespace tessera::compiler::lowering::internal
