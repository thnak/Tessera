// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/component.hpp"
#include "tessera/compiler/lowering/name_resolver.hpp"
#include "tessera/compiler/rules/component_analysis.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::lowering {

// The slice 5 `NameResolver` seam implemented from the symbol table the analysis pass builds
// (docs/design/jsx-ir-lowering.md section 3). Lowering a hook initial value, a dependency or an
// inline handler argument needs the component's scope, so slice 6 supplies the names the analysis
// already resolved instead of asking the caller for a map.
//
// Resolved: a destructured prop (`prop::<name>`), a state variable (`state::<name>`), a ref
// (`ref::<name>`), an animated value (`anim::<name>`), a member of a non-destructured props
// parameter (`props.x` gives `prop::x`, decision 8), a behavior output (`press.pressed` gives
// `beh::press.pressed`, behavior-hooks-v1.md section 6), and names added with `add_local` (handler
// parameters are IR locals, docs/specs/ir-v1.md section 2.1).
//
// A `const` local (`const x = pure_expr`) is not a reference: decision 8 inlines it, so `resolve`
// returns nullopt for it and `local_binding` hands back the initializer to lower in place at each
// use. That keeps `local::x` out of the IR, which has no such id.
//
// Not resolved, deliberately: a state setter or a handler name. They are function values, not
// expressions, and are looked up through the handler records instead.
//
// `declared_type` (NameResolver) reads the component's own written types: a `useState<T>` type
// argument or a string/number/boolean literal initial for a state cell, the declared props the
// caller supplies with `set_declared_props` (an IR type per prop), and a `const` local's written
// annotation. A name a handler parameter, loop variable or nested expression scope binds shadows
// every entry here, exactly as it shadows `resolve`.
class ComponentNames final : public NameResolver {
public:
    explicit ComponentNames(const rules::ComponentAnalysis& analysis);

    // Adds a name that resolves to itself. Handler parameters are action locals, and they shadow
    // declarations of the same name.
    void add_local(std::string name);
    // Issue #1884: a local whose declared IR type is known (a `.map` item and index, from the list
    // source), so a spread or member read can name its record members.
    void add_local(std::string name, std::string type);

    // ADR-066 item 4: binds a case body's state-parameter spelling (`s`) to the reducer cell's IR
    // id (`state::state`). The alias is checked before `entries_`, so — exactly as a JS parameter
    // shadows an outer binding — it wins over a component declaration of the same name (a
    // `useState` called `form` cannot steal a reducer whose parameter is also `form`). An empty
    // alias list (every other caller) leaves resolution unchanged.
    void add_state_alias(std::string source_name, std::string ir_id);
    // ADR-140 section 3.3 (#1798): a local bound by a destructured handler parameter (`({ detail
    // }) => ...`) resolves to a dotted action-local id (`@p0.detail`). Like a state alias it
    // shadows declarations and `const` locals of the same name.
    void add_pattern_alias(std::string source_name, std::string ir_id);
    // ADR-140 section 3.3 (#1798): a handler parameter local bound through an array pattern
    // (`([a, b]) => ...` or a mixed `([first, { x }]) => ...`). It has no dotted id; lowering
    // reads it as an `indexGet` chain over the hidden action-local `base`.
    void add_index_pattern_alias(std::string source_name, std::string base,
                                 std::vector<PatternAccessStep> path);

    // ADR-066 item 2: a `const x = <PureExpr>;` inside a handler body. It is a local like a
    // component-level one, so it is inlined at each use (decision 8) rather than referenced; this
    // records the initializer so `local_binding` can hand it back. `declared_type` reads the
    // written annotation when `type` carries it (the same rule component-level locals follow),
    // so a slice on an annotated handler local takes the string form even when its initializer
    // is a ternary the shape pass cannot name.
    void add_const_local(std::string name, const jsx::Expr* initializer,
                         std::optional<std::string> type = std::nullopt);

    // Scope support for the loop variables of slice 8: `local_count()` is a mark, and
    // `truncate_locals(mark)` drops the names added since (the template of a `.map` loop sees its
    // item and index; the code after the loop does not).
    [[nodiscard]] std::size_t local_count() const {
        return locals_.size();
    }
    void truncate_locals(std::size_t count);
    // ADR-140 section 3.1/3.2 (#1797): a full scope mark for a function body lowered against the
    // component's node state, so its parameters and block `const` locals are visible to JSX inside
    // the body and do not leak after it.
    struct ScopeMark {
        std::size_t locals = 0;
        std::size_t local_types = 0;
        std::size_t const_locals = 0;
        std::size_t typed_names = 0;
    };
    [[nodiscard]] ScopeMark mark_scope() const {
        return ScopeMark{locals_.size(), local_types_.size(), const_locals_.size(),
                         typed_names_.size()};
    }
    void restore_scope(ScopeMark mark);
    // The local names currently in scope, outermost first (issue #1196: a handler written inside a
    // list template reads the template's item and index through them).
    [[nodiscard]] std::span<const std::string> locals() const {
        return locals_;
    }

    [[nodiscard]] std::optional<std::string> resolve(std::string_view source_name) const override;
    [[nodiscard]] std::optional<PatternAccess>
    pattern_access(std::string_view source_name) const override;

    // Decision 8: the initializer of the `const` local `source_name`, for lowering to inline. A
    // dotted chain whose base is a local (`row.title` for `const row = props.row;`) returns the
    // base's initializer with `field` = `title`, so the caller appends it to the lowered ref. A
    // name shadowed by a handler parameter or a loop variable is not a local here: `resolve`
    // answers it first.
    [[nodiscard]] std::optional<LocalBinding>
    local_binding(std::string_view source_name) const override;

    // The declared IR type of a state cell, a destructured prop, a `props.x` field or an annotated
    // `const` local, spelled as `resolve` receives the chain; nullopt for anything else (a record
    // field, a handler parameter, an unannotated local). The component lowering sets the declared
    // props before the hooks lower, so a prop read in a hook initial already has its type.
    [[nodiscard]] std::optional<std::string>
    declared_type(std::string_view source_name) const override;

    // The component's declared props (name and IR type), lowered before the hooks and nodes so a
    // callback prop can be forwarded with its type (issue #286). `declared_type` reads them;
    // without this call a prop chain has no declared type and keeps the caller's fallback.
    void set_declared_props(std::span<const ir::Prop> props);

private:
    struct Entry {
        std::string name;
        std::string id;
    };

    // One `const` local of the component body: the name it introduces, the initializer to inline,
    // and the field an object pattern selected (`const { state } = io;` gives `io` and `state`).
    struct ConstLocal {
        std::string name;
        const jsx::Expr* initializer = nullptr;
        std::string field;
        std::optional<std::size_t> index;
    };
    struct TypedName {
        std::string name;
        std::string type;
    };

    // Records the local `name` of `statement` in `const_locals_`, if the statement gives it an
    // initializer to inline.
    void record_const_local(const jsx::Statement& statement, std::string_view name);

    std::vector<Entry> entries_; // declarations, in analysis order
    // State-parameter aliases (`s` -> `state::state`), checked before `entries_` (and inside the
    // dotted fallback below) so the parameter shadows a same-spelled component binding.
    std::vector<Entry> state_aliases_;
    // Array-destructured handler-parameter locals (`[a, b]`), which have no dotted id. Checked
    // with `state_aliases_` for shadowing; `pattern_access` answers the value.
    struct IndexPatternAlias {
        std::string name;
        std::string base;
        std::vector<PatternAccessStep> path;
    };
    std::vector<IndexPatternAlias> index_pattern_aliases_;
    std::vector<std::string> locals_;    // checked first
    std::vector<TypedName> local_types_; // parallel to locals_; type empty when unknown
    std::string props_param_;            // the non-destructured parameter, or empty
    // One entry per behavior hook call that returns outputs: the local name the call was bound to
    // (`press`) and the output names it returns, in manifest order. A reference `press.pressed`
    // resolves to `beh::press.pressed` (behavior-hooks-v1.md section 6). A bare-statement call has
    // no local name, so nothing can reference its outputs and it is not recorded here.
    struct BehaviorOutputs {
        std::string name;
        std::vector<std::string> outputs;
    };
    std::vector<BehaviorOutputs> behavior_outputs_;
    // The local names of bound `useResource` calls (`feed`), for `feed.status|data|error`.
    std::vector<std::string> resource_names_;
    // Decision 8: the `const` locals of the body, in declaration order. A local is inlined, never
    // referenced, so it is kept apart from `entries_`.
    std::vector<ConstLocal> const_locals_;
    // The declared IR type of a state cell or an annotated `const` local, in declaration order.
    // Kept apart from `entries_` (and from `resolve`) because a type is not an id; `declared_type`
    // is its only reader.
    std::vector<TypedName> typed_names_;
    // The declared props the caller supplied with `set_declared_props`: name and IR type.
    std::vector<TypedName> declared_props_;
};

} // namespace tessera::compiler::lowering
