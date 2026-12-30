// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/source_map.hpp"
#include "tessera/compiler/jsx/type_ast.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Parser output (docs/specs/jsx-subset-v1.md section 16.1). The AST is internal to the front end:
// the IR and code generation never include this header (AGENTS.md non-negotiable 4).
namespace tessera::compiler::jsx {

struct Expr;
struct JsxNode;
using ExprPtr = std::unique_ptr<Expr>;
using JsxPtr = std::unique_ptr<JsxNode>;

enum class ExprKind : std::uint8_t {
    Number,      // text = source spelling, number = value
    String,      // text = decoded contents
    Template,    // template_strings (cooked) interleaved with operands (substitutions)
    Boolean,     // boolean
    Null,        //
    Identifier,  // text = name
    Unary,       // text = operator, operands = [operand]
    Binary,      // text = operator, operands = [lhs, rhs]; also assignments the subset rejects
    Conditional, // operands = [test, then, else]
    Member,      // text = property name, operands = [object]; `a[i]` has text "[]" and [a, i]
    // `a?.b` (ADR-066 item 1): the same shape as Member, kept distinct so the lowering can require
    // an `optional<T>` base and produce the presence-guarded form. A plain `.` on an optional stays
    // an error, because it would read a field of a value that may be absent.
    OptionalMember,
    Call,   // operands = [callee, arguments...]; type_args for `useState<int>(0)`
    Array,  // operands = elements
    Object, // properties
    Jsx,    // jsx
    Arrow,  // params; operands = [body] or the statements of a block body
    Return, // `return e;` in a block body; operands = [value] or empty
    // ADR-066 item 2: control flow in a handler body.
    If,    // operands = [condition, then-block] or [condition, then-block, else-block]
    Block, // operands = the statements of a branch; the body of an `if`/`else`
    Const, // text = the name; operands = [value]. A local of a handler body (array_pattern: see
           // below)
    // ADR-066 item 4: the reducer form. `operands[0]` is the subject and the rest are `Block`s,
    // each with its `case` label first (a `default` has no label).
    Switch,
    // Issue #1524: `try { } catch (e) { } finally { }` in an async effect body. operands = [try
    // block, catch block, finally block] (a missing clause is an empty block), `text` the catch
    // variable (empty for `catch {}` and when there is no catch), `boolean` true when a catch
    // clause was written.
    Try,
    // ADR-111 item 1: `for (const x of <list>) <block>` in a handler body. `text` is the item name,
    // `operands` = [source, body-block]. Not an expression; only a handler statement lowers it.
    ForOf,
    // Issue #1884: `...list` inside an array literal or a call's argument list; `operands` = [the
    // spread list]. Lowering consumes it in arrays as `listConcat`, and in calls for `Math.max` /
    // `Math.min` (`maxOf` / `minOf`).
    Spread,
    // Issue #1884: `/pattern/`; `text` is the raw pattern, accepted only as the receiver of
    // `.test(text)`.
    Regex,
    // Issue #1533: a `break;`/`continue;` in a handler loop body. `text` is the keyword, so one
    // kind carries both jumps; lowering maps it to the `break`/`continue` IR actions. Only the
    // unlabeled form parses, and only inside a `for...of` body (the parser's loop depth).
    BreakContinue,
    // Issue #1524: `async function run() { ... }` declared in a `useEffect` body, with
    // `void run();` starting it (the `useEffect(() => { void run(); async function run() ... })`
    // spelling of an async effect). `text` is the name; operands are the statements of the body.
    // The async-effect rewrite folds the declaration into the effect arrow before the rules run.
    AsyncFunction,
    // The script dialect only (script.hpp): `while` and the classic `for`; operands = [init block,
    // test, update block, body block]. The component grammar never builds it.
    Loop,
};

struct ParamBinding {
    std::string key;   // the member read
    std::string local; // the name it is bound to
};

// ADR-140 section 3.3 (#1798): one step of an interpreted-tier destructuring path from a
// parameter value to a bound local. A path is a sequence of field reads (`{ user: { name } }`) or
// zero-based indexes (`[[a, b]]`), applied left to right with `indexGet`.
struct PatternStep {
    bool is_index = false;
    std::string field;
    std::size_t index = 0;
};

// One local bound by a destructured arrow parameter. `param` is the parameter position, `path`
// the steps from that parameter's value to the local, and `local` the name in the arrow body.
// Plain parameters have an empty path and bind `local` directly to the parameter.
struct ParamPatternBinding {
    std::size_t param = 0;
    std::vector<PatternStep> path;
    std::string local;
};

// ADR-128: a declared helper parameter, local or return type that an inlined expression crossed.
// The lowering converts a numeric value to it, as a call of a real function would, and rejects a
// value of another kind. `label` names the position for the diagnostic.
struct HelperBoundary {
    TypePtr type;
    std::string label;
};

struct ObjectProperty {
    std::string key; // decoded
    bool key_is_string = false;
    Span key_span;
    ExprPtr value;
};

// One node type for every expression so no RTTI or visitor machinery is needed. The comment on
// each ExprKind says which fields it uses; the others stay empty.
struct Expr {
    // Out of line (ast.cpp, issue #1893): destroying an Expr is recursive over its operands, and
    // every translation unit that owns one emitted its own weak destructor. Move stays defaulted
    // because declaring the destructor suppresses it; copy remains deleted by the unique_ptr
    // operands.
    Expr() = default;
    ~Expr();
    Expr(Expr&&) = default;
    Expr& operator=(Expr&&) = default;

    ExprKind kind = ExprKind::Null;
    Span span;
    // 1 + the largest height among children. The parser rejects heights above
    // Limits::max_nesting_depth, which bounds recursion in every later pass and in destruction.
    std::uint32_t height = 1;
    std::string text;
    double number = 0.0;
    bool boolean = false;
    std::vector<ExprPtr> operands;
    std::vector<std::string> template_strings;
    std::vector<ObjectProperty> properties;
    std::vector<std::string> params;
    // ADR-140 section 3.3 (#1798): flattened parameter bindings of an interpreted-tier arrow,
    // including plain parameters (empty path) and object/array destructuring paths. Empty for a
    // compiled-tier arrow and for legacy single-pattern shim forms, which keep `param_pattern` /
    // `array_pattern` below.
    std::vector<ParamPatternBinding> param_bindings;
    // `({ key, key: local }) =>`: the one destructured parameter, which then reads "{}" in
    // `params`. Only the NavLink shim consumes it.
    std::vector<ParamBinding> param_pattern;
    // ADR-124 slice 6: `[a, b]` array destructuring. On a `Const` (text "[]", only as
    // `const [a, b] = await Promise.all([...])`) these are the bound names; on an `Arrow` (only
    // as the callback of a `.then`, `.then(([a, b]) => ...)`) `params` holds the same names and
    // this marks the one parameter as an array pattern. Empty everywhere else.
    std::vector<std::string> array_pattern;
    std::vector<TypePtr> param_types; // one per param; null when the parameter is untyped
    TypePtr return_type;              // optional `): T =>` annotation
    TypePtr type_annotation;          // `const x: T = ...` in a handler body; null when untyped.
                                      // Lowering reads it as the local's declared type, so a
                                      // `.slice` on the local takes the string form.
    std::vector<TypePtr> type_args;
    bool arrow_block_body = false;
    // ADR-104 decision 2 (issue #1524): `async () => { ... }`, accepted only as the callback of
    // `useAsyncEffect`. Inside it `await e` is a Unary node whose operator text is `await`.
    bool is_async = false;
    // ADR-066 item 3: `{ ...record, field: value }`. The spread base is the record the written
    // members update; `properties` holds the written members. Null for an ordinary object literal.
    ExprPtr spread_base;
    // ADR-140 section 3.3 (#1798): an interpreted-tier object literal may spread more than once,
    // and a spread may stand anywhere among the properties. `spread_base` is still the first
    // spread (so every compiled-tier "has a spread" check keeps seeing one); `spread_base_position`
    // is the number of written properties before it. `spread_parts` holds the later spreads and
    // `spread_positions` their (parallel) property positions; a position equal to
    // `properties.size()` means after the last property. The compiled tier parses none of this:
    // its one spread must stay the first entry.
    std::size_t spread_base_position = 0;
    std::vector<ExprPtr> spread_parts;
    std::vector<std::size_t> spread_positions;
    // ADR-111 item 4: `[expr]: value` keys of an object literal. Empty when no key is computed;
    // otherwise parallel to `properties`, a null entry meaning a literal key. A separate list keeps
    // `ObjectProperty` a three-field aggregate that other passes build by value.
    std::vector<ExprPtr> computed_keys;
    // ADR-140 section 2: the target of a TypeScript `as T` assertion. The compiled tier drops it
    // as before (issue #1884); the interpreted tier lowers it to a checked cast when T is a
    // declared type. Null when the expression carries no assertion.
    TypePtr cast_type;
    // ADR-128: the types this value crossed while helpers were inlined, innermost first. Empty for
    // every expression the author wrote.
    std::vector<HelperBoundary> boundaries;
    JsxPtr jsx;
};

enum class JsxKind : std::uint8_t {
    Element,       // tag, attributes, children
    Fragment,      // children
    Text,          // text (already whitespace-collapsed and entity-decoded)
    ExprContainer, // expr; null for `{}` and `{/* comment */}`
};

enum class JsxAttrKind : std::uint8_t {
    Flag,       // `disabled`
    String,     // `a="x"`, string_value decoded
    Expression, // `a={expr}`
    Spread,     // `{...expr}`; name is empty
};

struct JsxAttribute {
    std::string name;
    Span name_span;
    JsxAttrKind kind = JsxAttrKind::Flag;
    std::string string_value;
    ExprPtr expr;
    Span span;
};

struct JsxNode {
    // Out of line for the same reason as Expr (ast.cpp, issue #1893).
    JsxNode() = default;
    ~JsxNode();
    JsxNode(JsxNode&&) = default;
    JsxNode& operator=(JsxNode&&) = default;

    JsxKind kind = JsxKind::Element;
    Span span;
    std::uint32_t height = 1;
    std::string tag; // Element: as written, including `.`/`:` of tags the subset rejects
    Span tag_span;
    bool self_closing = false;
    std::vector<JsxAttribute> attributes;
    std::vector<JsxPtr> children;
    std::string text;
    ExprPtr expr;
};

} // namespace tessera::compiler::jsx
