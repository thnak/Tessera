// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/front_end_options.hpp"
#include "tessera/compiler/jsx/store_decl.hpp"
#include "tessera/compiler/jsx/type_ast.hpp"
#include "tessera/compiler/jsx/value_namespace.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

// Module level of docs/specs/jsx-subset-v1.md sections 4 to 7. Like the rest of the AST it is
// internal to the front end; the IR never includes it.
namespace tessera::compiler::jsx {

// `Hook` is a project-declared `use...` function (docs/specs/custom-hooks-v1.md section 2). It is
// only produced when the experimental `FrontEndOptions::custom_hooks` switch is on; otherwise such
// a function is the `TESSERA_REACT_CUSTOM_HOOK` rejection and is parsed as a component.
//
// `Helper` is a lowercase `function` at module scope (issue #660's corpus): not a component, and
// its body is skipped rather than lowered, so the component beside it compiles.
enum class ItemKind : std::uint8_t {
    Unknown,
    Import,
    ReExport,
    TypeAlias,
    Const,
    Component,
    Hook,
    Helper
};

enum class StatementKind : std::uint8_t {
    Const,      // `const x = e;`, `const [a, b] = e;`: names, optional type, init
    Expression, // `useEffect(...);`: init holds the expression
};

// One entry of an object pattern at a custom-hook call site (docs/specs/custom-hooks-v1.md section
// 3): `const { page, next: goNext } = usePagination(...)`. `key` is the returned field, `local` the
// name the call site introduces (the key unless renamed with `:`).
struct PatternBinding {
    std::string key;
    std::string local;
    Span span;
    // `formState: { errors, isDirty }` of the react-hook-form shim (ADR-107 follow-up): one level
    // of nesting, accepted only at a `useForm` call site, where the forms shim consumes it. Empty
    // for every other binding.
    std::vector<PatternBinding> nested;
};

// One element of a `useMemo`/`useCallback` dependency list the parser desugared away (issue #829):
// a plain name and the span it was written at.
struct DependencyName {
    std::string name;
    Span span;
};

// Hooks are not special here: `const [x, setX] = useState<int>(0);` is a Const statement whose
// init is a Call with type_args. Recognising hooks is the analyzer's job.
struct Statement {
    StatementKind kind = StatementKind::Expression;
    Span span;
    std::vector<std::string> names;
    bool array_pattern = false;
    // An object pattern. Two producers, one field:
    //
    //   * `const { state } = io;` (issue #660's corpus) binds each listed field of the initializer
    //     to a local of the same name. The lowering rewrites it to one `const <field> =
    //     <init>.<field>;` per name, so the IR never sees a pattern. A renamed binding
    //     (`{ state: s }`) is not accepted: the subset has no rename form, and inventing one would
    //     put a second naming rule in the language.
    //   * a custom-hook call site (docs/specs/custom-hooks-v1.md section 3), only parsed with the
    //     experimental switch on, where a rename IS allowed because the expansion pass consumes it
    //     and it never reaches the rules or lowering.
    //
    // `key == local` for the first form, so one representation serves both.
    std::vector<PatternBinding> object_pattern;
    TypePtr type;
    ExprPtr init;
    // Set by `// Note: bind::<id>` on the line before a handler declaration or a `useEffect`
    // statement (spec 9.3). Empty when the statement has no annotation.
    std::string bind_id;
    Span bind_span;
    // ADR-110 (issue #1527): set by the `useStorage` / `useStorageJson` rewrite on the `useState`
    // it produced. `persist_key` is the literal storage key (empty: not persisted); `persist_json`
    // picks the JSON text form over the raw string.
    std::string persist_key;
    bool persist_json = false;
    // ADR-066 item 1 and issue #829: the dependency list a `useMemo`/`useCallback` was written
    // with, recorded before the desugar drops it so the rules pass can compare it with the inferred
    // set. `memo_hook` is `useMemo`/`useCallback` when the statement is a desugared memo/callback,
    // empty otherwise. `memo_array` is true when the author wrote an array; an absent one is
    // accepted and the pass knows not to look for it. `memo_deps` holds the plain-name elements in
    // written order; `memo_deps_span` is the whole array literal (the span of the "missing"
    // warning), and `memo_deps_error_span` is the first element that is not a plain name (offset 0,
    // length 0 when none), the span of the hard error.
    std::string memo_hook;
    bool memo_array = false;
    std::vector<DependencyName> memo_deps;
    Span memo_deps_span;
    Span memo_deps_error_span;
};

struct PropBinding {
    std::string name;
    Span span;
    ExprPtr default_value; // a literal, or null
};

// One positional parameter of a custom hook (docs/specs/custom-hooks-v1.md section 2): a name, a
// declared type and an optional literal default. No destructuring, no rest, no `this`. Distinct
// from `HookParam` in hook_manifest.hpp, which describes a *library* hook's parameter.
struct CustomHookParam {
    std::string name;
    Span span;
    TypePtr type;
    ExprPtr default_value; // a literal, or null
};

struct ImportName {
    // `name` is the name in the exporting module (or the local name of a re-export without
    // `from`); `local_name` is the `as` alias when one is written, empty otherwise.
    std::string name;
    Span span;
    std::string local_name;
    // TypeScript 4.5 inline `type` modifier: `import { useId, type ReactNode } from "react"`.
    // The binding introduces a type only and adds no runtime import edge, like `import type` but
    // per specifier (docs/specs/jsx-subset-v1.md section 4).
    bool type_only = false;

    // The name this binding introduces: the alias when written, else `name`.
    [[nodiscard]] std::string_view local() const {
        return local_name.empty() ? std::string_view(name) : std::string_view(local_name);
    }
};

// One positional parameter of a module-scope helper (ADR-066 item 4). A helper is not lowered, so
// its parameters are recorded only for the one helper the lowering reads: a reducer, whose
// `(state, action)` names and types are what its `switch` and its record results are keyed by.
struct HelperParam {
    std::string name;
    Span span;
    TypePtr type; // the written annotation; null when the parameter has none
};

struct ModuleItem {
    ItemKind kind = ItemKind::Unknown;
    Span span;
    // False after any error inside the item; an invalid component produces no IR (spec 14).
    bool valid = true;
    bool exported = false;
    // `export default function Name(...)` (ADR-066 item 1): the component is declared under its own
    // name, so the default-ness changes nothing downstream. Recorded so a later pass can report a
    // second default export if it ever matters.
    bool default_export = false;

    // Import: source and names; side_effect for `import "./x.css";`. A re-export (`ItemKind::
    // ReExport`) uses `names` the same way, with `source` empty for `export type { A };`.
    std::string source;
    std::vector<ImportName> names;
    bool side_effect = false;
    // `import styles from "./Card.module.css";` (issue #463): the local name the module's class map
    // is bound to. Empty for every other import. A default import of any other specifier stays
    // TESSERA_JSX_SUBSET_IMPORT.
    std::string css_module_binding;
    // `import type { ... }` / `export type { ... }`: the binding introduces types only, so it adds
    // no runtime import edge (docs/specs/jsx-subset-v1.md section 4).
    bool type_only = false;
    // `import React from "react"` / `import * as React from "react"` (ADR-066 item 1): accepted and
    // ignored, because the automatic JSX runtime means the binding is never read. Recorded so the
    // lowering skips the item instead of resolving a value that does not exist.
    bool ignored_react_import = false;
    // `const Name = lazy(() => import("./Name"));` (ADR-067 item 6, ADR-121,
    // docs/specs/pending-ui-v1.md section 7): lazy is lazy initialization, never code loading, so
    // the item is the named import of `Name` from the specifier plus the commitment to build
    // instances on first show. Recorded so a dump and a diagnostic can say which spelling the
    // author wrote.
    bool lazy_import = false;

    // TypeAlias, Const, Component.
    std::string name;
    Span name_span;
    TypePtr type; // alias target, const annotation, or component return type
    // Issue #1884: declared type parameters of a generic type alias or component declaration
    // (`type Column<Row> = ...`, `function Table<Row>(...)`). Empty for every non-generic item.
    std::vector<TypeParam> type_params;
    ExprPtr init; // Const
    // `init` with earlier constants replaced by their literals, when nothing else is in it. Such a
    // constant is inlined wherever a component reads its name.
    ExprPtr constant;

    // Component: zero or one parameter, the body statements, and the single returned element.
    bool has_props = false;
    bool props_destructured = false;
    std::string props_name;
    std::vector<PropBinding> props_bindings;
    TypePtr props_type;
    std::vector<Statement> body;
    JsxPtr returned;

    // Helper only: the positional parameters, in order. A component's single parameter is the
    // `props_*` fields above; the two never apply to the same item.
    std::vector<HelperParam> helper_params;

    // Hook (docs/specs/custom-hooks-v1.md section 2): the positional parameters and the returned
    // value. A hook has no props and no JSX return; `body` holds its statements and `hook_return`
    // the single `return` expression, which is a pure expression, an array literal or an object
    // literal. `returned` stays null for a hook.
    std::vector<CustomHookParam> hook_params;
    ExprPtr hook_return;

    // ADR-140 section 2: a module-scope user type guard (`function isDog(v: unknown): v is Dog
    // { return <predicate>; }`), parsed only for the interpreted tier. `type` is the Predicate
    // return type carrying the parameter name and the target type; `guard_body` is the returned
    // predicate expression, evaluated with the parameter bound.
    ExprPtr guard_body;
    // ADR-140 section 3.1 (#1797): a module-scope helper function body, parsed only for the
    // interpreted tier (compiled units keep skipping unrelated lowercase helpers). The body is a
    // `Block` of `const` locals and one final `return` expression.
    ExprPtr helper_body;

    // ADR-128: why a compiled-tier helper body could not be read as statements. The helper
    // expansion reports it; empty for every other item.
    std::string helper_error;
    Span helper_error_span;
    bool helper_impure = false; // the failure is a write, reported as impure
};

// ADR-128: one pure project helper, normalized to a single expression over its parameters. An
// importing module shares the template, so it is immutable once built.
struct HelperTemplate {
    std::string name;
    std::vector<std::string> params;
    std::vector<TypePtr> param_types; // one per param, same-file aliases resolved
    ExprPtr body;                     // parameters appear as identifiers; no helper call left
    std::size_t nodes = 0;            // expression nodes of `body`
    std::size_t depth = 1;            // 1 + the deepest helper this one inlined
    bool exported = false;
};

// One record alias this module imports from a declaring file, for the router shim's outlet
// context (issue #1187 item 1): the local name the import binds and the declaring record's
// canonical name — the name the lowering's record table and the context identity are keyed by.
// `body` is the declaring module's own object type, cloned by `import_outlet_types`, so the binding
// owns its shape and outlives the declaring module exactly as long as this module does (unlike
// `ImportedStore`, a borrowed view the driver keeps alive).
struct ImportedOutletType {
    std::string local;     // the name the import introduces here (`Row as R` -> `R`)
    std::string canonical; // the declaring record's name (`Row`)
    TypePtr body;          // the declaring record's object type, cloned
};

struct Module {
    // ADR-140 section 1: the tier this unit was parsed for (`FrontEndOptions::tier`).
    Tier tier = Tier::Compiled;
    // The dynamic features this unit uses, in sorted unique order (ADR-140 section 1). The
    // lowering copies the union of the unit's features into the additive IR `dynamicFeatures`
    // field (ir-v1.md section 1).
    std::vector<std::string> dynamic_features;
    std::vector<ModuleItem> items;
    // The zustand-shim stores (docs/specs/store-i18n-shims-v1.md), filled by the shim pass, which
    // also removes their `const` items. Empty for a module without `create`.
    std::vector<StoreDecl> stores;
    // Stores of other project files this module imports (issue #1113), bound by `import_stores`
    // before `expand_shims`; their hook calls are rewritten like a local store's.
    std::vector<ImportedStore> imported_stores;
    // Record aliases imported from other project files for `useOutletContext<T>` (issue #1187
    // item 1), bound by `import_outlet_types` before `expand_shims`, in import order. The shim
    // synthesizes the reader's context from the cloned body under the canonical name.
    std::vector<ImportedOutletType> imported_outlet_types;
    // `createContext` constants imported from other project files (issue #1533), bound by
    // `import_contexts`: a clone of the declaring `const`, under the same name, with the spans of
    // the import that introduced it.
    std::vector<ModuleItem> imported_contexts;
    // The string enums and `as const` objects this file declares (#1034), for the files that import
    // them.
    std::vector<ValueNamespace> namespaces;
    // Names read as `Name.member` or `typeof Name[...]` that were not a known namespace at that
    // point: a name declared later in the file or imported. The parse repeats seeded with the
    // declared ones, and a driver seeds the imported ones (`collect_imported_namespaces`).
    std::set<std::string> unresolved_namespace_reads;
    // ADR-128: the helpers this file declares, filled by the helper expansion, and the ones it
    // imports, bound by `import_helpers` before that expansion, keyed by the local name. A null
    // template is a helper that was already rejected in its own file.
    std::map<std::string, std::shared_ptr<const HelperTemplate>> helpers;
    std::map<std::string, std::shared_ptr<const HelperTemplate>> imported_helpers;
};

} // namespace tessera::compiler::jsx
