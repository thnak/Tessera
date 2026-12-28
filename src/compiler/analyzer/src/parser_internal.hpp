// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/front_end_options.hpp"
#include "tessera/compiler/jsx/lexer.hpp"
#include "tessera/compiler/jsx/parser.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx {

// True for a custom hook's name: `use` plus an uppercase letter (docs/specs/custom-hooks-v1.md
// section 2). `useState` and friends are core hooks, not declarations, so they are excluded by the
// uppercase rule only in the sense that a core hook is never declared in a project file.
[[nodiscard]] bool is_hook_declaration_name(std::string_view name);

// parser_number_hint.cpp (ADR-111 item 5): the `TESSERA_JSX_TYPE_NUMBER` fix-it for the type
// written next to `name` (a member, a state variable); empty `name` gives the neutral hint.
[[nodiscard]] std::string number_type_hint(std::string_view name);

// parser_type.cpp (issue #1884): built-in scalar type names that are never a string-literal
// union alias, used by the `Record`/`Map` key check here and in the module expansion.
[[nodiscard]] bool is_non_string_record_key(std::string_view name);

// parser_type_queries.cpp (issue #1884): whether a parsed type is a string-literal key union.
[[nodiscard]] bool is_string_literal_type(const TypeNode& type);

// parser_type_generics.cpp (issue #1884): clone `body` replacing each declared type parameter
// name with its matching argument. `budget` is decremented per substituted node; null when the
// declaration's arity does not match the application.
[[nodiscard]] TypePtr substitute_type_params(const TypeNode& body,
                                             const std::vector<TypeParam>& params,
                                             const std::vector<TypePtr>& args, Span call_span);

// parser_entries.cpp (issue #1533): whether `expr` is `Object.entries(<reference>)`.
[[nodiscard]] bool is_object_entries(const Expr& expr);
// `<reference>.entries()`, a map's own spelling of the same.
[[nodiscard]] bool is_entries_method(const Expr& expr);

// parser_handler_sugar.cpp (issue #1533): a name or a member chain, safe to read more than once.
[[nodiscard]] bool is_plain_reference(const Expr& expr);
// `xs.forEach((x) => ...)`: one plain parameter and a sync arrow.
[[nodiscard]] bool is_for_each_statement(const Expr& call);

// The locals of a `[key, value]` entry pattern; `value` is empty when only the key is bound.
struct EntryNames {
    std::string key;
    std::string value;
    Span key_span;
};

// Recursive-descent parser over the parser-driven Lexer. It holds one token of lookahead (`cur_`)
// that was lexed in the mode the previous advance() asked for, so every consumption site states
// the mode of the token that follows (see LexMode).
//
// Error model: fail() reports an error and sets `fatal_`; every loop and every parse function
// checks it and unwinds, so the parser stops at the first structural error. report() records a
// subset violation and parsing continues.
class Parser {
public:
    Parser(std::string_view source, const Limits& limits, const FrontEndOptions& options = {});

    JsxPtr parse_jsx_root();
    ExprPtr parse_expression_root();
    std::unique_ptr<Module> parse_module_root();
    TypePtr parse_type_root();

    template<typename Node> ParseResult<Node> finish(std::unique_ptr<Node> root) {
        ParseResult<Node> result;
        result.root = std::move(root);
        result.comments = lexer_.take_comments();
        result.diagnostics_truncated = sink_.truncated();
        result.diagnostics = sink_.take();
        return result;
    }

private:
    struct Checkpoint {
        Lexer::Mark lexer;
        DiagnosticSink::Mark sink;
        Token cur;
        std::uint32_t prev_end = 0;
        std::size_t brace_depth = 0;
        // The component-body context. A trial parse (an arrow component, a parenthesized arrow)
        // enters a component body and must leave the flags as it found them when it rewinds.
        bool in_component = false;
        std::string props_name;
    };

    // Holds `await_allowed_` for one arrow body and restores the enclosing value, so an arrow
    // nested in an async effect does not inherit the permission.
    class AwaitScope {
    public:
        AwaitScope(bool& flag, bool value)
            : flag_(flag),
              saved_(flag) {
            flag_ = value;
        }
        ~AwaitScope() {
            flag_ = saved_;
        }
        AwaitScope(const AwaitScope&) = delete;
        AwaitScope& operator=(const AwaitScope&) = delete;

    private:
        bool& flag_;
        bool saved_;
    };

    // Holds `loop_depth_` for one `for...of` body and restores the enclosing value, so a nested
    // arrow in a loop body starts at depth zero (issue #1533: `break` binds the innermost loop).
    class LoopScope {
    public:
        explicit LoopScope(Parser& parser)
            : parser_(parser),
              saved_(parser.loop_depth_) {
            ++parser_.loop_depth_;
        }
        ~LoopScope() {
            parser_.loop_depth_ = saved_;
        }
        LoopScope(const LoopScope&) = delete;
        LoopScope& operator=(const LoopScope&) = delete;

    private:
        Parser& parser_;
        std::size_t saved_;
    };

    // Counts one level of parser recursion; entered() is false (and the parse failed with
    // TESSERA_JSX_LIMIT_DEPTH) when the limit was hit.
    class DepthScope {
    public:
        explicit DepthScope(Parser& parser)
            : parser_(parser),
              entered_(parser.enter()) {}
        ~DepthScope() {
            if (entered_) {
                parser_.leave();
            }
        }
        DepthScope(const DepthScope&) = delete;
        DepthScope& operator=(const DepthScope&) = delete;
        [[nodiscard]] bool entered() const {
            return entered_;
        }

    private:
        Parser& parser_;
        bool entered_;
    };

    // parser.cpp
    void advance(LexMode mode);
    void advance_template();
    [[nodiscard]] Checkpoint checkpoint() const;
    void restore(Checkpoint saved);
    [[nodiscard]] bool at_punct(std::string_view punctuator) const {
        return cur_.is_punct(punctuator);
    }
    // `as` is lexed as a keyword for import/export renaming and `as const`, and `type` for type
    // aliases and import modifiers, but both are also contextual identifiers in binding and
    // value positions (a prop named `type` or `as`, a destructured local, a reference). Accept
    // them only where a name is being read.
    [[nodiscard]] bool at_name() const {
        return cur_.kind == TokenKind::Identifier || cur_.is_keyword("as") ||
               cur_.is_keyword("type");
    }
    [[nodiscard]] Span span_from(std::uint32_t begin) const {
        return Span{begin, prev_end_ - begin};
    }
    void fail(std::string_view code, std::string message, Span span, std::string suggestion = {});
    void fail_unexpected(std::string_view expected);
    void report(std::string_view code, std::string message, Span span, std::string suggestion = {});
    bool expect_punct(std::string_view punctuator, LexMode after);
    [[nodiscard]] bool enter();
    void leave() {
        --depth_;
    }
    [[nodiscard]] bool finish_node(Expr& expr);
    [[nodiscard]] bool finish_node(JsxNode& node);
    [[nodiscard]] bool finish_node(TypeNode& type);
    bool expect_semicolon();
    [[nodiscard]] std::string describe_current() const;
    // ADR-140 section 1: records one dynamic feature of the unit (sorted unique on the module).
    void note_dynamic(std::string_view feature) {
        if (tier_ == Tier::Interpreted) {
            dynamic_features_.insert(std::string(feature));
        }
    }

    // parser_expr.cpp
    ExprPtr parse_expr();
    ExprPtr parse_conditional();
    ExprPtr parse_binary(int min_precedence);
    ExprPtr parse_unary();
    ExprPtr parse_postfix();
    ExprPtr make_expr(ExprKind kind, std::uint32_t begin);
    ExprPtr make_operator(ExprKind kind, std::uint32_t begin, std::string op,
                          std::vector<ExprPtr> operands);

    // parser_primary.cpp
    ExprPtr parse_primary();
    ExprPtr parse_parenthesized_or_arrow();
    // `function` as an arrow value (ADR-140 3.1, #1797) or a component-body declaration.
    ExprPtr parse_function_value(std::uint32_t begin, bool require_name);
    ExprPtr parse_function_declaration(std::uint32_t begin, std::string& name);
    // `async () => { ... }`, the callback of `useAsyncEffect` (ADR-104 decision 2).
    ExprPtr parse_async_arrow();
    // Issue #1524: `async function run() { ... }` inside a `useEffect` callback body.
    ExprPtr parse_async_function_statement();
    // A `({ a, b: c }) =>` parameter is accepted only as the value of a JSX attribute (the
    // NavLink state, router-shim-v1.md section 4.2); the shim consumes it, any other use is
    // an unresolved name downstream. Set by the attribute parser, taken by the first paren.
    bool allow_param_pattern_ = false;
    // Issue #1533: the callback of `Object.entries(m).map(...)` destructures `[key, value]`, with
    // an optional index after it. Set by the call parser, taken by the first paren.
    bool allow_entry_param_ = false;
    bool parse_entry_pattern(EntryNames& names);
    bool as_object_entries(ExprPtr& source);
    // Whether `expr` is a list of entries: `Object.entries(m)`, `m.entries()` or a `.filter` of
    // one.
    [[nodiscard]] bool is_entry_source(const Expr& expr) const {
        return is_object_entries(expr) || is_entries_method(expr) || entry_chains_.contains(&expr);
    }
    bool keep_entry_chain(const Expr& call);
    // The `.filter` calls over entries, with the map each walks; the pointees live in the AST.
    std::map<const Expr*, const Expr*> entry_chains_;
    const Expr* filtered_entries_map_ = nullptr; // set by the rewrite of the call being built
    bool bind_loop_entry(Expr& source, Expr& body, const EntryNames& names,
                         std::uint32_t pattern_begin);
    bool rewrite_entries_map(std::vector<ExprPtr>& operands);
    // ADR-124 slice 6: `.then(([a, b]) => ...)` takes one array-pattern parameter. Set by the call
    // parser for the first argument of a `.then`, taken by the first paren.
    bool allow_array_param_ = false;
    bool parse_array_pattern(std::vector<std::string>& names);
    bool parse_param_pattern(std::vector<ParamBinding>& pattern);
    struct ArrowSignature {
        std::vector<std::string> params;
        std::vector<TypePtr> types;
        std::vector<ParamBinding> pattern;
        std::vector<std::string> array_pattern;
        std::vector<ParamPatternBinding> bindings;
        TypePtr return_type;
    };
    // ADR-140 section 3.3 (#1798): interpreted-tier arrow parameters with object/array
    // destructuring. The list parser is called just after `(` and stops before `)`; it fills
    // `params` with one placeholder or name per parameter, `types`, and `bindings`.
    bool parse_interpreted_arrow_params(ArrowSignature& signature);
    bool parse_interpreted_param(ArrowSignature& signature);
    bool parse_binding_pattern(std::size_t param, std::vector<PatternStep> path,
                               ArrowSignature& signature);
    bool parse_function_signature(ArrowSignature& signature, std::string& name);
    ExprPtr parse_arrow(std::uint32_t begin, ArrowSignature signature);
    // ADR-066 item 2: the statements a handler block body may hold.
    bool parse_statement_list(std::vector<ExprPtr>& statements);
    ExprPtr parse_block_statement();
    ExprPtr parse_if_statement();
    // Issue #1524: `try { } catch (e) { } finally { }`, accepted only in an async effect body.
    ExprPtr parse_try_statement();
    ExprPtr parse_branch_block();
    ExprPtr parse_const_in_block();
    ExprPtr parse_const_array_pattern(std::uint32_t begin);
    // Issue #1533: `break;` / `continue;` as a handler statement; the parser owns the loop-depth
    // rule (rejected by name at depth zero, labeled forms always rejected).
    ExprPtr parse_jump_statement();
    // ADR-066 item 4: the reducer form.
    ExprPtr parse_switch_statement();
    // parser_handler_sugar.cpp and parser_switch.cpp (issue #1533): statements rewritten to forms
    // the later passes already have.
    bool parse_statement_into(std::vector<ExprPtr>& out);
    ExprPtr desugar_switch(Expr& node);
    ExprPtr desugar_for_each(ExprPtr call);
    bool parse_const_object_pattern(std::vector<ExprPtr>& out);
    bool parse_object_binding(std::vector<std::pair<std::string, std::string>>& names,
                              std::vector<Span>& spans);
    bool append_field_consts(const Expr* source,
                             const std::vector<std::pair<std::string, std::string>>& names,
                             const std::vector<Span>& spans, std::vector<ExprPtr>& out);
    // parser_collections.cpp (ADR-111): `for (const x of list) { ... }` and `new Set(...)`.
    ExprPtr parse_for_of_statement();
    ExprPtr parse_new_expression();
    // Issue #1533: the constrained accumulating `let` + `for...of` form (parser_accumulation.cpp).
    bool try_parse_accumulating_loop(std::vector<ExprPtr>& statements);
    ExprPtr fold_accumulator_body(ExprPtr body, const std::string& accumulator,
                                  Span accumulator_span);
    ExprPtr parse_case_body(bool& broke);
    // Whether the helper body about to be parsed declares a `switch` (a reducer).
    bool helper_has_switch();
    // ADR-066 item 4: the body of a reducer helper, recorded on the item.
    bool parse_reducer_body(ModuleItem& item);
    ExprPtr parse_template();
    ExprPtr parse_array();
    ExprPtr parse_object();
    ExprPtr parse_rejected_keyword();
    ExprPtr parse_return_statement();
    void check_call_rules(const Expr& call);
    void check_attribute_rules(const JsxAttribute& attribute);
    bool parse_call_type_args(std::vector<TypePtr>& type_args);

    // parser_type.cpp
    TypePtr parse_type_expr();
    TypePtr parse_type_intersection();
    TypePtr parse_type_primary();
    TypePtr parse_typeof_values(std::uint32_t begin);
    // Issue #1884: `(typeof X)[number]` over a string-literal array constant and
    // `keyof typeof X` over a map-typed or literal object constant.
    TypePtr parse_parenthesized_typeof(std::uint32_t begin);
    TypePtr parse_keyof_typeof(std::uint32_t begin);
    // ADR-140 section 2: `v is T` return type of a helper (user type guard), interpreted tier
    // only. Returns null (after rewinding the probe) when the return type is not a predicate.
    TypePtr parse_type_predicate();
    void check_type_guard_param(const ModuleItem& item);
    bool parse_guard_body(ModuleItem& item);
    // Issue #1884: `keyof Row` over a type parameter or alias normalizes to `string` (the subset
    // keys are strings; the `keyof typeof X` forms above keep their literal unions).
    TypePtr parse_keyof_type(std::uint32_t begin);
    TypePtr make_string_literal_union(const std::vector<std::string>& values, Span span);
    TypePtr parse_tuple_type(std::uint32_t begin);
    TypePtr parse_type_object(std::uint32_t begin);
    TypePtr parse_type_function(std::uint32_t begin);
    bool expect_type_close();

    // parser_module.cpp
    bool parse_item(ModuleItem& item);
    bool parse_import(ModuleItem& item);
    bool parse_reexport(ModuleItem& item);
    bool parse_type_alias(ModuleItem& item);
    // Issue #1884: `<Row, T extends Bound>` after a type alias or component name.
    bool parse_type_params(ModuleItem& item);
    bool parse_interface(ModuleItem& item);
    bool parse_enum(ModuleItem& item);
    // After `const X = { ... }`: a trailing `as const`, and the literal members of the object.
    bool finish_const_object(ModuleItem& item);
    // `Color.Red` over a known namespace: the literal, or null (and a diagnostic) when the name has
    // no such member. Returns the input untouched when `object` names no namespace.
    ExprPtr resolve_namespace_member(ExprPtr object, std::string name, std::uint32_t begin);
    // parser_type_expand.cpp: Partial/Required/Pick/Omit and intersections of records, expanded
    // once the whole module is parsed so an alias may be declared after its use.
    void expand_type_forms(Module& module);
    bool parse_const_item(ModuleItem& item);
    // ADR-066 item 1: `const Name = (props: Props) => { ... }`, rewound when it is a constant.
    bool parse_arrow_component(ModuleItem& item);
    bool reject_arrow_component(ModuleItem& item, std::optional<Checkpoint> attempted);
    // ADR-067 item 6 / ADR-121: `const Name = lazy(() => import("./Name"));` is lazy init, never
    // code loading. It becomes the import `import { Name } from "./Name";` plus the lazy
    // commitment, so the component is used directly.
    bool parse_lazy_import(ModuleItem& item);
    bool parse_import_names(ModuleItem& item);
    void check_module_source(ModuleItem& item, Span span);
    void recover_to_next_item(std::uint32_t item_start);
    [[nodiscard]] bool at_item_start() const;

    // parser_component.cpp
    bool parse_component(ModuleItem& item);
    bool parse_component_param(ModuleItem& item);
    bool parse_component_body(ModuleItem& item);
    bool parse_statement(ModuleItem& item);
    bool parse_const_statement(Statement& statement);
    // ADR-066 item 1: the safe forms of `useMemo`/`useCallback` become the value they wrap.
    void desugar_memo_or_callback(Statement& statement);
    bool parse_returned_element(ModuleItem& item);

    // parser_hook.cpp (spike #659, ADR-065): a project-declared `use...` function.
    bool parse_hook(ModuleItem& item);
    bool parse_hook_params(ModuleItem& item);
    bool parse_hook_body(ModuleItem& item);
    bool parse_hook_return(ModuleItem& item);

    // bind_pairing.cpp
    void check_item_comments(ModuleItem& item, bool pair_inside);
    void check_remaining_comments();
    void skip_comments_before_current();

    // parser_jsx.cpp
    ExprPtr parse_jsx_expression();
    JsxPtr parse_jsx_element(LexMode after);
    JsxPtr parse_jsx_after_lt(std::uint32_t begin, LexMode after);
    JsxPtr parse_fragment(std::uint32_t begin, LexMode after);
    JsxPtr parse_named_element(std::uint32_t begin, LexMode after);
    bool parse_tag_name(std::string& name, Span& span);
    bool parse_attributes(JsxNode& element);
    bool parse_attribute(JsxNode& element);
    bool parse_attribute_value(JsxAttribute& attribute);
    bool parse_children(JsxNode& parent, Span opening);
    bool parse_closing_tag(const JsxNode& element, Span opening, LexMode after);
    void add_text_child(JsxNode& parent);
    void add_container_child(JsxNode& parent);
    void check_tag_name(const std::string& name, Span span);

    Limits limits_;
    SourceMap map_;
    DiagnosticSink sink_;
    Lexer lexer_;
    Token cur_;
    std::uint32_t prev_end_ = 0;
    std::size_t brace_depth_ = 0; // `{` minus `}` consumed since the item start; for recovery
    Span closing_lt_;             // the `<` that started the closing tag found by parse_children
    std::size_t depth_ = 0;
    // ADR-058 typing rule 1 (#547): the members of every string `enum` and `as const` object
    // declared so far in the file. `Color.Red` is replaced by the literal at parse time, so the
    // rules, lowering and IR only ever see a literal. A name declared after its use is not known
    // yet, which is the same order TypeScript needs for an `enum` at module scope.
    NamespaceTable value_namespaces_;
    // Issue #1884 type-level queries over top-level constants declared earlier: the string
    // literals of an array constant (`(typeof screens)[number]`) and constants whose annotation is
    // `Record`/`Map`/`ReadonlyMap` (`keyof typeof presets` has string keys).
    std::map<std::string, std::vector<std::string>> const_string_arrays_;
    std::set<std::string> const_map_consts_;
    std::set<std::string> declared_namespaces_; // the ones this file declares (#1034)
    std::set<std::string> unresolved_member_reads_;
    // Local names of the zustand `create` import that may carry a type argument (issue #1115).
    std::set<std::string> generic_callees_;
    std::size_t conditional_then_depth_ = 0; // > 0 while parsing the then-branch of `?:`
    // ADR-104 decision 2 (issue #1524). `async_arrow_allowed_` is set by the call parser for the
    // first argument of `useAsyncEffect` and consumed by the first primary expression, so `async`
    // is accepted nowhere else; `next_arrow_async_` hands the flag to `parse_arrow`; and
    // `await_allowed_` holds only while the body of that arrow is parsed (an arrow nested in it
    // clears it), so `await` keeps its rejection everywhere else.
    bool async_arrow_allowed_ = false;
    bool next_arrow_async_ = false;
    bool await_allowed_ = false;
    // Issue #1524: the first argument of `useEffect(...)` may hold `async function run() { ... }`
    // and `void run();`; `parse_arrow` consumes the flag into its body scope, so a nested arrow
    // never inherits it. `async_function_allowed_` and `void_allowed_` are true only while that
    // effect callback's body is parsed (and, for `await_allowed_`, the async function's body).
    bool effect_body_allowed_ = false;
    bool async_function_allowed_ = false;
    bool void_allowed_ = false;
    // Issue #1533: `for...of` bodies currently being parsed in this arrow. A jump binds the
    // innermost loop, so `break`/`continue` need depth > 0; a nested arrow resets it (parse_arrow).
    std::size_t loop_depth_ = 0;
    // Issue #1533: the loop depth at which the innermost handler `switch` was opened, so a `break`
    // that would leave that switch from inside an `if` is refused.
    std::optional<std::size_t> switch_depth_;
    struct SwitchClause {
        bool labelled = false;
        bool broke = false;
    };
    class SwitchScope {
    public:
        explicit SwitchScope(Parser& parser)
            : parser_(parser),
              outer_(parser.switch_depth_) {
            parser.switch_depth_ = parser.loop_depth_;
        }
        ~SwitchScope() {
            parser_.switch_depth_ = outer_;
        }
        SwitchScope(const SwitchScope&) = delete;
        SwitchScope& operator=(const SwitchScope&) = delete;

    private:
        Parser& parser_;
        std::optional<std::size_t> outer_;
    };
    std::vector<SwitchClause> switch_clauses_;     // of the `switch` parsed last
    bool last_statement_self_terminating_ = false; // `xs.forEach` is accepted only at a start
    std::size_t statement_begin_ = std::string::npos;
    // Issue #1533: inside an arrow block body a rejected `let` names the accumulator form, and
    // while parsing that loop body the accumulator assignment is parsed for the fold check.
    std::size_t block_body_depth_ = 0;
    std::string accumulator_name_;
    bool in_component_ = false; // inside a component body: enables the props-spread rule
    std::string props_name_;    // name of the props parameter, empty when destructured
    std::set<std::string> css_module_names_; // `import styles from "./x.module.css"` bindings
    // A `useForm(...)` statement was parsed: the forms shim (ADR-107) consumes `{...register("x")}`
    // and `{...field}` spreads, so the spread rule lets them through; shim_forms.cpp refuses any it
    // left behind.
    bool forms_hook_seen_ = false;
    std::set<std::string> bind_ids_; // every bind id (and reserved cleanup id) seen in the file
    // ADR-050 section 3.1 (issue #177): the bindings of `const nav = useService<T>();` seen so far
    // in the current component. A method call on one is a service call the rules pass checks
    // against the project manifest, not an array method, so `nav.push(route)` is not rejected here.
    std::set<std::string> service_bindings_;
    std::size_t comment_cursor_ = 0; // comments before this index were already checked
    // Spike #659: the experimental custom-hook switch. Off means a `use...` function keeps the
    // `TESSERA_REACT_CUSTOM_HOOK` rejection and is parsed as a component, as before.
    bool custom_hooks_ = false;
    // ADR-140 section 1: the tier of the unit being parsed and the dynamic features it used.
    Tier tier_ = Tier::Compiled;
    bool keep_entry_patterns_ = false;
    std::set<std::string> dynamic_features_;
    bool fatal_ = false;
    // ADR-111 item 5: the member or variable a type is being written for, so a bare `number` can
    // name the likely `int` or `float`. Empty outside a member type or a `const` statement.
    std::string number_context_;
};

} // namespace tessera::compiler::jsx
