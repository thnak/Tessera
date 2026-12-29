// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace tessera::compiler::ir {

struct Node;

// docs/specs/ir-v1.md section 4.
//
// `OptionalField` and `Coalesce` are the two additive kinds of ADR-066 item 1 (`a?.b` and `a ?? b`
// over an `optional<T>`). `ListFilter`, `ListSlice` and `RecordUpdate` are the three of ADR-066
// item 3. `ListMap` and `ListReduce` (issue #1533) are the value forms of the array methods that
// already exist in render position. All of them are optional in the format: a module that writes
// none of them is byte-identical to the IR before them, so `irVersion` stays 1 (ir-v1-expr.md
// section 12).
enum class ExprKind : std::uint8_t {
    Literal,
    Ref,
    Binary,
    Unary,
    Conditional,
    Template,
    Call,
    Array,
    Record,
    // `a?.b`: `operands[0]` is the optional base, `id` the field name. The result is `optional<T>`
    // of the field's type: absent when the base is absent, otherwise the field.
    OptionalField,
    // `a ?? b`: `operands[0]` is the optional value, `operands[1]` the fallback. The result is the
    // inner type of the optional.
    Coalesce,
    // `list.filter(item => <bool>)` (ADR-066 item 3): `operands[0]` is the list, `id` the item name
    // and `operands[1]` the pure bool predicate. The result is a list of the same element type.
    ListFilter,
    // `list.slice(start, end)` (ADR-066 item 3): `operands[0]` is the list and the rest are the
    // int bounds, in source order. The result is a list of the same element type.
    ListSlice,
    // `{ ...record, field: value }` (ADR-066 item 3, ADR-051): `type` is the declared record name,
    // `id` the base record's ref id, and `fields` the written members. The result is the record.
    RecordUpdate,
    // A catalog message read (issue #1046, docs/design/message-format.md section 5): `id` is the
    // stable message id and `fields` the named arguments of its ICU MessageFormat pattern. The
    // result is a string that depends on the locale epoch.
    Message,
    // `[...a, x, ...b]` (ADR-111 item 3): every operand is a list, in source order, and the result
    // is their concatenation. A single element is written as a one-element `array`, so the kind
    // needs no per-operand flag. The result is a list of the operands' element type.
    ListConcat,
    // `list.sort(...)` (issue #1625): `operands[0]` is the list. `op` is the mode:
    // `"default"` (no comparator), `"key"` (`sortBy(item => <key>)`, `id` binds the item and
    // `operands[1]` is the key) or `"less"` (`sort((a, b) => <bool>)`, `id` and `id2` bind the two
    // items and `operands[1]` is the strict-less predicate). The result is a list of the same
    // element type, stably sorted; the source is never mutated.
    ListSort,
    // `list[i]` (issue #1610, ADR-134): `operands[0]` is the list, `operands[1]` the int index
    // and `operands[2]` the fallback, the value of an index outside the list (the zero value of
    // the result type unless the source wrote `list[i] ?? d`). `id` is an optional dotted member
    // path read from the element (`rows[i].label` is the path `label`). The result is the
    // element (or the member) when the index is in range and the fallback otherwise, so the read
    // is total.
    ListIndex,
    // `list.map(item => <value>)` in a value position (issue #1533): `operands[0]` is the list,
    // `id` binds the item, `id2` binds the index (empty when the arrow takes only the item) and
    // `operands[1]` is the pure element expression. The result is a list whose element type is the
    // element expression's type. A JSX-returning `.map` is the render loop, not this kind.
    ListMap,
    // `list.reduce((acc, item) => <value>, init)` (issue #1533): `operands[0]` is the list,
    // `operands[1]` the initial value and `operands[2]` the pure fold expression. `id` binds the
    // accumulator and `id2` the item: the IR carries two binding fields, so a third (index)
    // parameter is rejected at lowering. The result is the fold expression's type; an empty list
    // yields the initial value. The initial argument is required (no JS no-init overload).
    ListReduce,
    // Issue #1612: a declared handler carried by a static context provider. `id` is the handler's
    // IR id (`handler::N` or `bind::<id>`) and `type` the context's `handler` type spelling. It
    // is a compile-time reference, never a run-time function value.
    HandlerRef,
    // `list.findIndex(item => <bool>)` / `(item, index)` (issue #1884): `operands[0]` is the
    // list, `id` binds the item and `id2` the optional index, `operands[1]` is the pure bool
    // predicate. The result is the zero-based first matching index as an `int`, or -1.
    ListFindIndex,
    // ADR-140 section 2 (#1796): a user type guard call. `id` binds the parameter, `operands[0]`
    // is the value tested and `operands[1]` the guard body (a bool expression over `id`). The
    // result is a bool; the interpreted tier only.
    TypeGuard,
    // ADR-140 section 2 (#1796): a checked cast of `operands[0]` to the declared type in `type`.
    // The result is the converted value or a CastFailure value when the shape does not fit;
    // never an exception or undefined behavior. The interpreted tier only.
    CheckCast,
    // ADR-140 section 3.1 (#1797): a function value (closure). `params` names the parameters in
    // order and `operands[0]` is the body expression. The interpreted tier only.
    Lambda,
    // ADR-140 section 3.1 (#1797): invoke a function value. `operands[0]` is the callee and the
    // rest are arguments. The interpreted tier only.
    Invoke,
    // ADR-140 section 3.2 (#1797): a declared component used as a value (`<C/>` where `C` is
    // computed at run time, or a component passed to a higher-order component). `id` names the
    // component (`comp::Name`). The interpreted tier only.
    ComponentRef,
    // ADR-140 section 3.1/3.2 (#1797): a JSX element as a first-class value (a render prop's
    // result, a function component returned by an HOC, a dynamic child). Carries the node template
    // the scene walk builds in the evaluator's captured scope. The interpreted tier only.
    Element,
};

struct Null {};
// A literal is null, bool, int, float or string. Int and float stay distinct so the writer can
// print `1` and `1.0` differently.
using LiteralValue = std::variant<Null, bool, std::int64_t, double, std::string>;

struct Expr;
using ExprPtr = std::unique_ptr<Expr>;

// One piece of a template: literal text when `expr` is null, otherwise an expression.
struct TemplatePart {
    std::string text;
    ExprPtr expr;
};

// One field of a `record` expression (section 4.3): the member name and its value. Fields keep
// member order; a value position literal may be written bare only in a JSON value position, so a
// field value is always an expression object in the writer (like any other operand).
struct RecordField {
    std::string name;
    ExprPtr value;
};

// Operand order: binary {left, right}; unary {value}; conditional {test, then, else};
// call {args...}. A malformed operand count is reported by the validator, not by the type.
struct Expr {
    // Out of line (ir.cpp, issue #1893 build-time experiment): destroying an Expr is recursive over
    // its operands, and every translation unit that owns an Expr emitted its own copy of the weak
    // destructor. Move stays defaulted because declaring the destructor suppresses it; copy remains
    // deleted by the unique_ptr operands.
    Expr() = default;
    ~Expr();
    Expr(Expr&&) = default;
    Expr& operator=(Expr&&) = default;

    ExprKind kind = ExprKind::Literal;
    LiteralValue literal; // Literal
    std::string id;  // Ref: reference id; Call: callee; ListSort/ListMap: first binding; ListIndex:
                     // path; ListReduce: the accumulator binding
    std::string id2; // ListSort: second comparator binding (`"less"` only); ListMap: the index
                     // binding; ListReduce: the item binding
    std::string op;  // Binary, Unary; ListSort: mode
    std::vector<std::string> params; // Lambda: parameter names in order
    std::vector<ExprPtr> operands;   // Binary, Unary, Conditional, Call
    std::vector<TemplatePart> parts; // Template
    std::string type;                // Record: the declared record name
    // Ref, RecordUpdate (its base): bit `i` is set when the first `i + 1` segments of `id` name a
    // nullable value that a condition proves present, so the read goes through it (ir-v1-expr.md
    // section 4.1, "narrowed reads"). Zero for every other kind.
    std::uint32_t present = 0;
    std::vector<RecordField> fields; // Record: one entry per member value, in member order
    // Element: the JSX node template as a value. Shared so copying an Expr keeps the template
    // immutable and the IR tree remains acyclic (the template owns its own expressions).
    std::shared_ptr<Node> element;
};

ExprPtr make_literal(LiteralValue value);
ExprPtr make_ref(std::string id);
ExprPtr make_binary(std::string op, ExprPtr left, ExprPtr right);
ExprPtr make_unary(std::string op, ExprPtr value);
ExprPtr make_conditional(ExprPtr test, ExprPtr then_value, ExprPtr else_value);
ExprPtr make_call(std::string callee, std::vector<ExprPtr> args);
ExprPtr make_template(std::vector<TemplatePart> parts);
// Array (list) literal: one operand per element (docs/specs/ir-v1.md section 4). Lowering accepts
// literal elements only, and only where the subset spec allows an array literal (a `useState`
// initial of a declared `T[]` type, a list-loop source or a top-level constant).
ExprPtr make_array(std::vector<ExprPtr> elements);
// Record value (section 4.3, ADR-051): a declared record name plus one field per written member,
// in member order. The first slice accepts literal, nested-record and array-of-literal field values
// only; the validator is what enforces that and the field set.
ExprPtr make_record(std::string type, std::vector<RecordField> fields);
// `a?.b` (ADR-066 item 1): the optional base and the field name. The result is an `optional<T>` of
// the field's type, absent when the base is absent.
ExprPtr make_optional_field(ExprPtr base, std::string field);
// `a ?? b` (ADR-066 item 1): the optional value and the fallback. The result is the optional's
// inner type.
ExprPtr make_coalesce(ExprPtr value, ExprPtr fallback);
// `list.filter(item => <bool>)` (ADR-066 item 3): the list, the item name the predicate binds, and
// the pure bool predicate.
ExprPtr make_list_filter(ExprPtr list, std::string item, ExprPtr predicate);
// `list.slice(start, end)` (ADR-066 item 3): the list and the int bounds in source order.
ExprPtr make_list_slice(ExprPtr list, std::vector<ExprPtr> bounds);
// `{ ...record, field: value }` (ADR-066 item 3): the declared record name, the base record's ref
// id, and the written members in member order.
ExprPtr make_record_update(std::string type, std::string base, std::vector<RecordField> fields);
// `[...a, x]` (ADR-111 item 3): the list operands in source order; an element is a one-element
// array.
ExprPtr make_list_concat(std::vector<ExprPtr> parts);

// `list.sort(...)` (issue #1625): the list, the mode (`default`, `key` or `less`), the binding
// names (item; item and other) and the key expression or less predicate (absent for `default`).
ExprPtr make_list_sort(ExprPtr list, std::string mode, std::string item, std::string other,
                       ExprPtr value);

// `list[i]` (issue #1610, ADR-134): the list, the int index, the fallback for an index outside the
// list and an optional dotted member path read from the element.
ExprPtr make_list_index(ExprPtr list, ExprPtr index, ExprPtr fallback, std::string path = {});

// `list.map(item => <value>)` in a value position (issue #1533): the list, the item and index
// binding names (the index binding empty when the arrow takes only the item) and the pure element
// expression. The result's element type is the element expression's type.
ExprPtr make_list_map(ExprPtr list, std::string item, std::string index, ExprPtr value);

// `list.reduce((acc, item) => <value>, init)` (issue #1533): the list, the accumulator and item
// binding names, the initial value and the pure fold expression, in source order.
ExprPtr make_list_reduce(ExprPtr list, std::string acc, std::string item, ExprPtr initial,
                         ExprPtr value);

// `list.findIndex(item[, index] => <bool>)` (issue #1884): the list, the item and index binding
// names (the index empty when the arrow takes only the item) and the pure bool predicate.
ExprPtr make_list_find_index(ExprPtr list, std::string item, std::string index, ExprPtr predicate);

// ADR-140 section 2 (#1796): `guard(value)` where `predicate` is the user type guard's body with
// the guard parameter bound to `param`. The result is a bool.
ExprPtr make_type_guard(std::string param, ExprPtr value, ExprPtr predicate);

// ADR-140 section 2 (#1796): a checked cast of `value` to `type`; returns the converted value or
// a CastFailure value, never an error.
ExprPtr make_check_cast(std::string type, ExprPtr value);

// ADR-140 section 3.1 (#1797): a function value with the parameter names and one body expression.
ExprPtr make_lambda(std::vector<std::string> params, ExprPtr body);
// ADR-140 section 3.1 (#1797): call a function value with arguments.
ExprPtr make_invoke(ExprPtr callee, std::vector<ExprPtr> args);
// ADR-140 section 3.2 (#1797): a component declaration as a value (`comp::<Name>`).
ExprPtr make_component_ref(std::string id);
// ADR-140 section 3.1/3.2 (#1797): a JSX element as a value, carrying its node template.
ExprPtr make_element(std::shared_ptr<Node> element);

// A catalog message read: the message id and one named argument per placeholder value.
ExprPtr make_message(std::string id, std::vector<RecordField> arguments);

// Issue #1612: a declared handler reference carried by a context provider; `type` is the context
// handler type spelling.
ExprPtr make_handler_ref(std::string id, std::string type);

TemplatePart text_part(std::string text);
TemplatePart expr_part(ExprPtr expr);

// The element type of a list written out with literals of one type (`["a", "b"]`): `string`,
// `bool`, `int` or `double`, or the record name of rows of one record whose fields are literals.
// Empty for anything else.
[[nodiscard]] std::string_view constant_list_element(const Expr& expr);

// docs/specs/ir-v1-expr.md section 5: the source a `loop` may repeat over. It is a list `Ref`, or a
// `listFilter`/`listSlice`/`listSort`/`listMap` whose own list is (recursively) an allowed source;
// `listFilter`/`listSlice`/`listSort` keep the innermost list's element type, or a list of literals
// of one type (`constant_list_element`). Anything else (a scalar literal, a call, a record update,
// a `binary`, a `listReduce`) is not a source. The IR validator and codegen share this one
// predicate so an accepted module and a runnable module cannot disagree.
[[nodiscard]] bool is_list_source(const Expr& expr);

// The innermost `Ref` of an allowed list source: the ref itself, or the ref under any number of
// `listFilter`/`listSlice`/`listSort`/`listMap` wrappers. Null when `expr` is not an allowed list
// source.
[[nodiscard]] const Expr* list_source_ref(const Expr& expr);

} // namespace tessera::compiler::ir
