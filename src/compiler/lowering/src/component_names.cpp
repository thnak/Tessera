// SPDX-License-Identifier: MIT

// Slice 5's NameResolver seam, implemented from the analysis symbol table (docs/design/
// jsx-ir-lowering.md section 3), plus decision 8's local table.

#include "expression_lowering_internal.hpp"
#include "hook_lowering_internal.hpp"
#include "tessera/compiler/lowering/component_names.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace tessera::compiler::lowering {

// Decision 8: the initializer a `const` local stands for. A plain `const x = e;` inlines `e`; an
// object pattern `const { state } = io;` inlines `io.state`, so the field is kept beside the
// initializer. An array pattern (`const [a, b] = e;`) has no single initializer per name, so it
// gets no entry and stays unresolved rather than inlining half of the pattern.
void ComponentNames::record_const_local(const jsx::Statement& statement, std::string_view name) {
    if (statement.init == nullptr) {
        return;
    }
    if (!statement.object_pattern.empty()) {
        // An object pattern binds each listed field of the initializer to a local; a rename
        // (`const { state: s } = io` in the interpreted tier) records the written key, not the
        // local name, as the field to append.
        std::string field(name);
        for (const jsx::PatternBinding& binding : statement.object_pattern) {
            if (binding.local == name && binding.nested.empty()) {
                field = binding.key;
                break;
            }
        }
        const_locals_.push_back(
            {std::string(name), statement.init.get(), std::move(field), std::nullopt});
        return;
    }
    if (statement.array_pattern) {
        // ADR-140 section 3.3 (#1798): `const [a, b] = list` binds element i to names[i].
        for (std::size_t i = 0; i < statement.names.size(); ++i) {
            if (statement.names[i] == name) {
                const_locals_.push_back(
                    {std::string(name), statement.init.get(), std::string(), i});
                return;
            }
        }
        return;
    }
    const_locals_.push_back({std::string(name), statement.init.get(), std::string(), std::nullopt});
}

ComponentNames::ComponentNames(const rules::ComponentAnalysis& analysis) {
    record_module_constants(analysis);
    for (const rules::Symbol& symbol : analysis.symbols) {
        switch (symbol.kind) {
        case rules::SymbolKind::Prop:
            entries_.push_back({symbol.name, "prop::" + symbol.name});
            break;
        case rules::SymbolKind::State: {
            entries_.push_back({symbol.name, "state::" + symbol.name});
            // `declared_type`: the cell's written type, or the type of a literal initial when
            // `<T>` is omitted (the same inference `lower_state` makes). A dynamic initial has
            // no declared type here, so the name stays untyped rather than guessed.
            if (analysis.item != nullptr && symbol.statement < analysis.item->body.size()) {
                const jsx::Statement& declaration = analysis.item->body[symbol.statement];
                if (declaration.init != nullptr && declaration.init->operands.size() == 2 &&
                    declaration.init->operands[1]) {
                    std::optional<std::string> type;
                    if (!declaration.init->type_args.empty() && declaration.init->type_args[0]) {
                        type = internal::lower_written_type(*declaration.init->type_args[0]);
                    } else {
                        type = internal::initial_literal_type(*declaration.init->operands[1]);
                    }
                    if (type && !symbol.name.empty()) {
                        typed_names_.push_back({symbol.name, std::move(*type)});
                    }
                }
            }
            break;
        }
        case rules::SymbolKind::Ref:
            entries_.push_back({symbol.name, "ref::" + symbol.name});
            break;
        case rules::SymbolKind::AnimatedValue:
            entries_.push_back({symbol.name, "anim::" + symbol.name});
            break;
        case rules::SymbolKind::Environment:
            // `const bp = useBreakpoint();` reads `env::bp` (docs/specs/jsx-subset-v1.md section
            // 7.1, issue #692). Without this the reference pass reported the value as an unresolved
            // name, so no component could read an environment hook.
            entries_.push_back({symbol.name, "env::" + symbol.name});
            break;
        case rules::SymbolKind::PropsParam:
            if (props_param_.empty()) {
                props_param_ = symbol.name;
            }
            break;
        case rules::SymbolKind::Local:
            // Decision 8: a local is inlined, never referenced, so it is recorded in its own table
            // instead of `entries_`. The analysis already gives the statement that declares it.
            if (analysis.item != nullptr && symbol.statement < analysis.item->body.size()) {
                record_const_local(analysis.item->body[symbol.statement], symbol.name);
                // `declared_type`: a written annotation (`const s: string = ...`) is the local's
                // declared type. An unannotated local stays untyped; its initializer's shape is
                // classified by the caller instead (a string literal receiver needs no table).
                const jsx::Statement& declaration = analysis.item->body[symbol.statement];
                if (declaration.type != nullptr && !symbol.name.empty() &&
                    declaration.object_pattern.empty() && !declaration.array_pattern) {
                    if (const std::optional<std::string> type =
                            internal::lower_written_type(*declaration.type);
                        type) {
                        typed_names_.push_back({symbol.name, *type});
                    }
                }
            }
            break;
        case rules::SymbolKind::TransitionPending:
        case rules::SymbolKind::DeferredValue:
            // Resolved by the behavior loop below: the value is the behavior's one output
            // (`beh::<name>.isPending`, `beh::<name>.value`), not an entry of its own.
            break;
        case rules::SymbolKind::Observable:
            // `const route = useObservable(nav.route);` reads `obs::route`; a record's field is
            // the entry's id plus the field (`obs::route.title`), like a record-typed state.
            entries_.push_back({symbol.name, "obs::" + symbol.name});
            break;
        case rules::SymbolKind::Resource:
            // `feed.status`, `feed.data` and `feed.error` resolve through `resource_names_`
            // below; the bare `feed` is a record, not a value.
            break;
        case rules::SymbolKind::Mutation:
            // ADR-115: `save.isPending`, `save.isError` and `save.error` read the state cells the
            // mutation lowering adds, so they are ordinary dotted-name entries; the bare `save` is
            // not a value, and `save.mutate` is a call (`lower_mutate_call`).
            entries_.push_back(
                {symbol.name + ".isPending", "state::mut_" + symbol.name + "_pending"});
            entries_.push_back({symbol.name + ".isError", "state::mut_" + symbol.name + "_failed"});
            entries_.push_back({symbol.name + ".error", "state::mut_" + symbol.name + "_error"});
            break;
        case rules::SymbolKind::StageClock:
            // ADR-126: `clock.elapsed`, `.delta` and `.frame` are the Stage clock. The bare
            // `clock` is not a value; the validator allows the refs in Stage element props only.
            for (const char* field : {"elapsed", "delta", "frame"}) {
                entries_.push_back(
                    {symbol.name + "." + field, std::string("stage::clock.") + field});
            }
            break;
        case rules::SymbolKind::TransitionStart:
        case rules::SymbolKind::StateSetter:
        case rules::SymbolKind::Dispatch:
        case rules::SymbolKind::Service:
        case rules::SymbolKind::Handler:
            // Function values have no IR expression. A `Dispatch` is one (ADR-066 item 4): the
            // `dispatch` name is not a value, and a call of it lowers to a `dispatch` action. A
            // `Service` binding is the same: its only use is a method call (`callService`).
            break;
        }
    }
    // A behavior hook call that returns outputs makes each output readable as `<local>.<field>`
    // (behavior-hooks-v1.md section 6). Recorded here rather than in `entries_` because the
    // reference is dotted: the base name alone is not a value, so `press` on its own must stay
    // unresolved while `press.pressed` resolves.
    // ADR-067 item 1: a bound `useResource` result is read as `feed.<member>`. A bare call has no
    // name, so nothing can read it and it is not recorded here.
    for (const rules::ResourceInfo& resource : analysis.resources) {
        if (!resource.name.empty()) {
            resource_names_.push_back(resource.name);
        }
    }
    for (const rules::BehaviorInfo& behavior : analysis.behaviors) {
        if (behavior.name.empty() || behavior.outputs.empty()) {
            continue;
        }
        if (!behavior.value_name.empty()) {
            // `useTransition`: `isPending` is the output itself, not `isPending.isPending`.
            entries_.push_back(
                {behavior.value_name, "beh::" + behavior.name + "." + behavior.outputs.front()});
            continue;
        }
        behavior_outputs_.push_back({behavior.name, behavior.outputs});
    }
}

void ComponentNames::add_local(std::string name) {
    local_types_.push_back({name, {}});
    locals_.push_back(std::move(name));
}

void ComponentNames::add_local(std::string name, std::string type) {
    local_types_.push_back({name, std::move(type)});
    locals_.push_back(std::move(name));
}

void ComponentNames::add_pattern_alias(std::string source_name, std::string ir_id) {
    pattern_aliases_.push_back({std::move(source_name), std::move(ir_id)});
}

void ComponentNames::add_index_pattern_alias(std::string source_name, std::string base,
                                             std::vector<PatternAccessStep> path) {
    index_pattern_aliases_.push_back({std::move(source_name), std::move(base), std::move(path)});
}

std::optional<PatternAccess> ComponentNames::pattern_access(std::string_view source_name) const {
    for (const IndexPatternAlias& alias : index_pattern_aliases_) {
        if (alias.name == source_name) {
            return PatternAccess{alias.base, alias.path};
        }
    }
    return std::nullopt;
}

// Registered before the component's own locals, so those shadow them; a prop, state or other
// component name of the same spelling keeps the constant out altogether.
void ComponentNames::record_module_constants(const rules::ComponentAnalysis& analysis) {
    for (const jsx::ModuleItem* item : analysis.constants) {
        const bool shadowed =
            std::any_of(analysis.symbols.begin(), analysis.symbols.end(),
                        [&](const rules::Symbol& symbol) { return symbol.name == item->name; });
        if (shadowed) {
            continue;
        }
        add_const_local(item->name, item->constant.get(),
                        item->type ? internal::lower_written_type(*item->type)
                                   : internal::initial_literal_type(*item->constant));
    }
}

void ComponentNames::add_const_local(std::string name, const jsx::Expr* initializer,
                                     std::optional<std::string> type) {
    if (initializer == nullptr) {
        return;
    }
    // `const s = value;` is still a string: an unannotated alias keeps that much of its source.
    if (!type && (initializer->kind == jsx::ExprKind::Identifier ||
                  initializer->kind == jsx::ExprKind::Member)) {
        const std::optional<std::string> source =
            declared_type(internal::reference_chain(*initializer));
        if (source == "string") {
            type = source;
        }
    }
    if (type && !name.empty()) {
        typed_names_.push_back({name, std::move(*type)});
    }
    const_locals_.push_back({std::move(name), initializer, std::string(), std::nullopt});
}

void ComponentNames::truncate_locals(std::size_t count) {
    if (count < locals_.size()) {
        locals_.resize(count);
        local_types_.resize(count);
    }
}

void ComponentNames::restore_scope(ScopeMark mark) {
    locals_.resize(std::min(mark.locals, locals_.size()));
    local_types_.resize(std::min(mark.local_types, local_types_.size()));
    const_locals_.resize(std::min(mark.const_locals, const_locals_.size()));
    typed_names_.resize(std::min(mark.typed_names, typed_names_.size()));
}

std::optional<std::string> ComponentNames::resolve(std::string_view source_name) const {
    for (const std::string& local : locals_) {
        if (local == source_name) {
            return std::string(source_name);
        }
    }
    // A field of a local (a handler parameter): `e.value` keeps the dotted id, as a loop item does
    // (decision 8). The IR validator resolves `e` against the action locals.
    const std::size_t dot = source_name.find('.');
    if (dot != std::string_view::npos) {
        const std::string_view base = source_name.substr(0, dot);
        for (const std::string& local : locals_) {
            if (local == base) {
                return std::string(source_name);
            }
        }
    }
    // A name bound by a destructured parameter shadows every component declaration of the same
    // spelling, as a JS parameter shadows an outer binding.
    for (const Entry& alias : pattern_aliases_) {
        if (alias.name == source_name) {
            return alias.id;
        }
    }
    // An array-destructured handler parameter has no dotted id; `pattern_access` answers it, and
    // it must still shadow a component declaration of the same spelling.
    for (const IndexPatternAlias& alias : index_pattern_aliases_) {
        if (alias.name == source_name) {
            return std::nullopt;
        }
    }
    for (const Entry& entry : entries_) {
        if (entry.name == source_name) {
            return entry.id;
        }
    }
    // ADR-066 item 3: a field of a record-typed state, `state.name`. The state itself is an entry
    // (`state` -> `state::state`), so the dotted form is the entry's id plus the field. The IR
    // validator checks the field against the record type, so an unknown field is reported there
    // rather than here.
    if (dot != std::string_view::npos) {
        const std::string_view base = source_name.substr(0, dot);
        // The alias's dotted fallback first, for the same shadowing reason as the exact match
        // above: `s.count` is the cell's field, never the colliding binding's.
        for (const Entry& alias : pattern_aliases_) {
            if (alias.name == base) {
                return alias.id + std::string(source_name.substr(dot));
            }
        }
        for (const IndexPatternAlias& alias : index_pattern_aliases_) {
            if (alias.name == base) {
                return std::nullopt; // an indexed alias has no dotted id; pattern_access answers
            }
        }
        for (const Entry& entry : entries_) {
            if (entry.name == base) {
                return entry.id + std::string(source_name.substr(dot));
            }
        }
    }
    // A behavior output: `<local>.<field>` resolves to `beh::<local>.<field>` (behavior-hooks-v1.md
    // section 6). Only a field the hook actually returns resolves; `press.nope` stays unresolved so
    // the IR validator reports it rather than the generator inventing an accessor.
    for (const BehaviorOutputs& behavior : behavior_outputs_) {
        if (source_name.size() <= behavior.name.size() + 1 ||
            source_name.compare(0, behavior.name.size(), behavior.name) != 0 ||
            source_name[behavior.name.size()] != '.') {
            continue;
        }
        const std::string_view field = source_name.substr(behavior.name.size() + 1);
        for (const std::string& output : behavior.outputs) {
            if (output == field) {
                return "beh::" + behavior.name + "." + std::string(field);
            }
        }
    }
    // A resource member: `feed.status` resolves to `res::feed.status`. Only the three members of
    // pending-ui-v1.md section 3.1 resolve; `feed.nope` stays unresolved for the validator.
    for (const std::string& resource : resource_names_) {
        if (source_name.size() <= resource.size() + 1 ||
            source_name.compare(0, resource.size(), resource) != 0 ||
            source_name[resource.size()] != '.') {
            continue;
        }
        const std::string_view member = source_name.substr(resource.size() + 1);
        // `feed.data.title` is a field of a record-typed `.data` (issue #1525); the IR validator
        // checks the path against the record type.
        if (member == "status" || member == "data" || member == "error" ||
            member.substr(0, 5) == "data.") {
            return "res::" + resource + "." + std::string(member);
        }
    }
    // `props.x` of a non-destructured parameter is a prop reference (decision 8). Nested fields
    // stay dotted (`prop::row.label`); the IR validator checks them against the record type.
    if (!props_param_.empty() && source_name.size() > props_param_.size() + 1 &&
        source_name.compare(0, props_param_.size(), props_param_) == 0 &&
        source_name[props_param_.size()] == '.') {
        return "prop::" + std::string(source_name.substr(props_param_.size() + 1));
    }
    return std::nullopt;
}

std::optional<LocalBinding> ComponentNames::local_binding(std::string_view source_name) const {
    // A handler parameter or a loop variable shadows a local of the same name (decision 8), and
    // `resolve` answers it as an action local, so it is not inlined here.
    for (const std::string& local : locals_) {
        if (local == source_name) {
            return std::nullopt;
        }
    }
    // A name bound by a destructured parameter shadows a `const` local of the same spelling, as it
    // shadows a component entry in `resolve`.
    {
        const std::string_view alias_base = source_name.substr(0, source_name.find('.'));
        for (const Entry& alias : pattern_aliases_) {
            if (alias.name == alias_base) {
                return std::nullopt;
            }
        }
        for (const IndexPatternAlias& alias : index_pattern_aliases_) {
            if (alias.name == alias_base) {
                return std::nullopt;
            }
        }
    }
    // `row.title` for `const row = props.row;`: the base is the local, the rest is the field to
    // append to whatever the initializer lowers to.
    std::string_view base = source_name;
    std::string_view field;
    if (const std::size_t dot = source_name.find('.'); dot != std::string_view::npos) {
        base = source_name.substr(0, dot);
        field = source_name.substr(dot + 1);
    }
    for (auto it = const_locals_.rbegin(); it != const_locals_.rend(); ++it) {
        const ConstLocal& local = *it;
        if (local.name != base) {
            continue;
        }
        LocalBinding binding;
        binding.initializer = local.initializer;
        binding.index = local.index;
        // The pattern's own field comes first: `const { state } = io;` then `state.x` reads
        // `io.state.x`.
        binding.field = local.field;
        if (!field.empty()) {
            if (!binding.field.empty()) {
                binding.field += '.';
            }
            binding.field += field;
        }
        return binding;
    }
    return std::nullopt;
}

std::optional<std::string> ComponentNames::declared_type(std::string_view source_name) const {
    // A handler parameter or a loop variable shadows every declaration of the same spelling, and
    // its type is not declared here, so the answer is the caller's fallback (the same rule
    // `local_binding` follows). A dotted chain of a shadowed base is shadowed too.
    const std::string_view base = source_name.substr(0, source_name.find('.'));
    for (const TypedName& typed : local_types_) {
        if (typed.name == source_name && !typed.type.empty()) {
            return typed.type;
        }
    }
    // The strings of a text change payload: `e.value`, `e.target.value`.
    for (const TypedName& typed : local_types_) {
        if (typed.name == base && typed.type == "TextChangeEvent") {
            const std::string_view field = source_name.substr(base.size());
            if (field == ".value" || field == ".target.value" || field == ".currentTarget.value") {
                return "string";
            }
        }
    }
    for (const std::string& local : locals_) {
        if (local == base) {
            return std::nullopt;
        }
    }
    for (const Entry& alias : pattern_aliases_) {
        if (alias.name == base) {
            return std::nullopt;
        }
    }
    for (const IndexPatternAlias& alias : index_pattern_aliases_) {
        if (alias.name == base) {
            return std::nullopt;
        }
    }
    // `props.x` of a non-destructured parameter: the field's declared type, as `resolve` reads
    // the same chain. A deeper field (`props.row.label`) has no declared type without the record
    // table, so it stays with the fallback.
    if (!props_param_.empty() && source_name.size() > props_param_.size() + 1 &&
        source_name.compare(0, props_param_.size(), props_param_) == 0 &&
        source_name[props_param_.size()] == '.') {
        const std::string_view field = source_name.substr(props_param_.size() + 1);
        if (field.find('.') == std::string_view::npos) {
            for (const TypedName& prop : declared_props_) {
                if (prop.name == field) {
                    return prop.type;
                }
            }
        }
        return std::nullopt;
    }
    // A bare name only: a record field (`state.name`, `prop.name`) has no declared type here
    // without the record table, so a field read keeps the caller's fallback.
    if (source_name.find('.') != std::string_view::npos) {
        return std::nullopt;
    }
    for (auto it = typed_names_.rbegin(); it != typed_names_.rend(); ++it) {
        if (it->name == source_name) {
            return it->type;
        }
    }
    for (const TypedName& prop : declared_props_) {
        if (prop.name == source_name) {
            return prop.type;
        }
    }
    return std::nullopt;
}

void ComponentNames::set_declared_props(std::span<const ir::Prop> props) {
    declared_props_.clear();
    declared_props_.reserve(props.size());
    for (const ir::Prop& prop : props) {
        declared_props_.push_back({prop.name, prop.type});
        if (prop.optional && !prop.default_value && !prop.type.starts_with("optional<")) {
            marker_props_.push_back(prop.name);
        }
    }
}

} // namespace tessera::compiler::lowering
