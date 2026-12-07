# Store and i18n shims: `zustand` and `i18next` over Observable and the locale service

Status: design note for issue #550 (ADR-058 section 5 step 3). Normative text:
[`store-i18n-shims-v1.md`](../specs/store-i18n-shims-v1.md). Conventions (package layout, coverage-table
format, the three `TESSERA_SHIM_*` codes) are established by the router shim,
[`router-shim.md`](router-shim.md). Terms: **Observable** is `tessera::appfw::Observable<T>`
([`observable.md`](observable.md)); the **locale service** is `LocaleService`
([`i18n-v1.md`](../specs/i18n-v1.md)).

## Store: zustand-shaped, over Observable

A React project keeps cross-component state in a module-level `create` call:

```tsx
const useCart = create<Cart>()((set) => ({ count: 0, add: () => set((s) => ({ count: s.count + 1 })) }));
const count = useCart((s) => s.count);
```

The Tessera counterpart of a store is an `Observable<T>` owned by the application scope and read
through a service: it coalesces writes per frame, wakes subscribers once per flush and never allocates
per change ([`observable.md`](observable.md)). The shim is therefore a *typing and lowering contract*
over that, not a second state container:

- `create<T>()(initializer)` declares a store: a record type `T` (ADR-051) and an initializer whose
  non-function fields are the initial value and whose function fields are actions. It lowers to a
  generated `StoreService` interface per store with one `Observable<T>` and one method per action, so
  a test or the Studio preview substitutes a fake exactly as for any service (ADR-050).
- The hook call `useCart((s) => s.count)` is a render-time read of one field: the selector is a path
  (`s.field`, `s.a.b`), never code, so the dependency is known at compile time and compares by value.
  Reading needs the render-time observable read that the services manifest reserves
  (`observables`, ADR-050 open question 6); that is why `create` is **pending** (#1045) and is
  recognised and rejected with the form to use meanwhile.
- `set(partial)` and `set((s) => partial)` become a record update on the observable; `get()` reads it.
  Actions are handler bodies in the existing subset (setter-like statements), so no new statement kind.
- Middleware (`persist`, `devtools`, `immer`, `subscribeWithSelector`) is outside the table:
  persistence is the Storage service, devtools is the devtools protocol, immer has no mutation model
  in a statically typed record.

Alternatives rejected: a JS-shaped store object (no JS runtime, ADR-024); lowering every store to
`useState` lifted to the root (loses the cross-component write coalescing and the preview/native
parity of a service).

## i18n: `react-i18next` subset over the locale service

`useTranslation().t("greeting", { name })` is the dominant spelling. The locale service already owns
the resolved locale, a compiled message catalog with a fallback chain, an epoch that advances only on
a real change and a `changed()` observable ([`i18n-v1.md`](../specs/i18n-v1.md) sections 1, 5, 8).
The shim maps names to those and does not run i18next:

- `t(key, values)` with a **literal key**: the key is checked against the catalog at build time and
  the call lowers to a catalog read that depends on the locale epoch, so a locale change repaints
  once. A non-literal key is `TESSERA_SHIM_FORM` (a key that cannot be checked cannot be extracted).
- Interpolation `{{name}}` maps to the ICU MessageFormat argument `{name}` of i18n-v1 section 2; the
  catalog is ICU, so a ported JSON resource is converted by a one-time tool, not at run time.
- Plurals: `t("items", { count })` selects the ICU `plural` form of the key; i18next's `_one`/`_other`
  suffix keys are converted with the resource.
- `changeLanguage(tag)` is a service call (`LocaleService::set_requests`).
- Everything that configures i18next at run time (`init`, `use`, backends, detectors,
  `createInstance`, namespaces) is outside the table: the catalog is a build input and the app root
  configures the service in C++.

The lowering needed two things Tessera did not have, and #1046 added both: the ICU MessageFormat slice of
#195 (`i18n_message_format.hpp`) and an IR expression that reads a catalog message (`message`,
[`ir-v1-expr.md`](../specs/ir-v1-expr.md) section 4; both landed in farm 31). The reactivity is not new machinery: the shim pass
binds the built-in `LocaleService` and a `useObservable` read of its `epoch_changed` observable, and the
`message` read depends on that observable (the read collector adds its bit), so the existing observable
bit and `schedule_update()` repaint every `t` of the component once per locale change. `useTranslation`, `t` and
`changeLanguage` are **supported**; what is not covered is listed in the spec
([`store-i18n-shims-v1.md`](../specs/store-i18n-shims-v1.md) section 4.2).

## Store service (#1045, front-end half)

The shim pass (`src/compiler/analyzer/src/shim_store.cpp`) validates a module-level
`const useCart = create<Cart>()(...)`, moves it out of the module items into `Module::stores`
(`jsx/store_decl.hpp`) and rewrites the hook calls of the same file:

| Written | Becomes |
|---|---|
| `const count = useCart((s) => s.count)` | `const store_cart = useService<CartStore>();` once, `const store_cart_state = useObservable(store_cart.state);` once, `const count = store_cart_state.count;` |
| `const add = useCart((s) => s.add)` | the binding is dropped and `add(2)` becomes `store_cart.add(2)`; a bare `onClick={add}` of a parameterless action becomes `() => store_cart.add()`; no subscription |

The service `CartStore` is derived, not listed in `ui/services.json`: one observable `state` of the
record type and one `void` method per action (`rules/store_service.hpp`), visible to
`useService` like the built-in router service. The rules, the IR and the evaluator see only
service calls and `obs::` reads; **one dirty bit per field of the state record** (see
[`observable-render-read.md`](observable-render-read.md) section 4), so a selector of one field
re-runs only the bindings that read that field.

A store used from another file (#1113): the code generator driver parses every file of the import
closure, then finishes them in import order. For each import it calls `import_stores`
(`jsx/shim_expansion.hpp`), which records the declaring module's `StoreDecl` in
`Module::imported_stores` under the local name of the import (`useCart as useBag` works), before
`expand_shims` rewrites the importer; the hook rewrite, the derived service requirement and the
dropped import names all follow. The IR `stores` entry is still emitted once, from the declaring
file. The state record type is not imported by the component (the rewrite never names it); the
driver resolves the import, so the declaring file must be part of the run (a project root or
package root, as for every other import). Single-source tools are covered in the next section.

### Single-source tools and multi-file input (#1121)

Three paths parse one text and resolve no import. They are not the same problem:

| Path | State |
|---|---|
| `diagnose_source` (`tools/codegen/diagnose.cpp`) | stays one text by contract (a one-buffer page); the multi-file form is `diagnose_project`, which walks the entry's import closure (`ProjectWalk`) |
| `diagnose_project`, the scene preview and the CSS report (`tools/codegen/project_walk.hpp`) | **binds store imports** (this slice): see below |
| MCP `lower_source_to_ir_json` / `lower_project_to_ir_json` (`tools/mcp/src/in_memory_ir.cpp`) | `get_ir` with `source` alone stays one text; with `files` (companions `{path, text}`) it runs `ProjectWalk` over text plus companions and lowers the closure, so shims expand and store imports bind (#1204) |
| `index_file` (`src/compiler/analysis/src/file_indexer.cpp`) | out of scope on purpose: it indexes the source as written (spans, symbols, references), never the rewritten tree, so there is nothing to bind |

The rule for a multi-file input is the driver's, not a new one: `import_stores` once per
value import that names a project file, in import order, on the importer **before** its
`expand_custom_hooks`, with the declaring file already expanded. `ProjectWalk::visit` keeps its
pre-order over units (the order of the stylesheets, and so the cascade, follows it), so it cannot
finish a declaration first by walking; instead `bind_store_imports` parses and expands each declaring
file once into a side cache (`declaring_of`, destroyed after the units whose analysis points into it),
and binds from that. The file is still visited as a unit later, which is where its own parse, expansion
and analysis failures are reported; a target that is missing or does not parse binds nothing here, so the store hook stays unknown (the
analysis error of a file that does not import it) and a parse failure is reported by that file's own visit. A declaring file
binds nothing itself, so an import cycle needs no guard. The resolution of a specifier to a file is the
walk's, which mirrors the lowering's (`find_project_file`: the path without its extension), so the
walk, the binding and the lowering agree on which file an import means.

For a tool that takes a list of companion sources next to one text (the MCP path), the same walk is
the implementation: build a `ProjectInput` from the text and the companions and run `ProjectWalk`,
rather than a second resolver. `create` under an alias (`import {
create as makeStore }`, #1115): the parser records the local name of the `zustand` `create` import
and accepts type arguments on a call of it.

Accepted `create` form: curried, `T` a record alias of the same file, the initializer an arrow
returning one object literal; a field is a literal (or a literal object/array), an action is an arrow
with plain-typed parameters whose body is a sequence of `set(partial)` / `set((s) => partial)` calls
reading the state, the parameters and `get()`. Anything else is `TESSERA_SHIM_FORM`. A selector is a
field path (`s.a.b`) or a whole action; the whole state, a computed selector, a store hook in a
handler, an effect or a custom hook is `TESSERA_SHIM_FORM`.

### The generated class (#1102)

The shim pass also leaves, per action, the `set` calls in source order, with every `get()` replaced by
the name of the state; and the seed object of the field values. Lowering (`store_lowering.cpp`) turns
them into the IR `stores` entry ([`ir-v1.md`](../specs/ir-v1.md) section 2.3): the seed is a `record`
expression of the declared record; each `set` is the written members of its partial as ordinary pure
expressions, where `state` (`state.count`) and the parameters are action locals. The record lowerer
does the member checks, so an unknown member or a seed that leaves a member out is
`TESSERA_IR_RECORD_VALUE` and a name that is neither is `TESSERA_IR_UNRESOLVED`.

Codegen (`emit_store.cpp`) writes one flat header per store, `CartStore.store.hpp` (generated paths
have no directory), declaring `tessera::store::CartStore`: `kServiceId`, an
`Observable<Cart>` seeded from the record, `state()` (the accessor the derived manifest names) and one
void method per action. A `set` copies the state, assigns the written members from expressions over the
state as it was before the call, and calls `Observable::set`, so the existing coalescing (one
notification per flush, nothing for an unchanged value) applies; a second `set` of the same action reads
what the first left. The class is registered like any service
(`context.provide<tessera::store::CartStore>(store)`), and a component that requires it includes the
header through the service's `header`, so it builds with no `ui/services.json` entry.

The preview has no service, so `seed_component_scope` evaluates the store's seed record into the
component's `obs::` entry for the `state` observable; the first frame shows the initial state, and an
action in the preview is a service call the host mocks, as for any service.

Still open: the MCP in-memory path does not expand shims or bind imports (#1204).

## What this slice ships

The coverage tables, the typed packages (`packages/zustand`, `packages/react-i18next`,
`packages/i18next`), the import checks (`TESSERA_SHIM_UNSUPPORTED` with the
form to use now), the port-check rows (class B), and the tests of each rejected form. The i18n lowering
landed with #1046 (section above); the store lowering is #1045 and needs the observable read.

## Open

- Whether the one-time resource conversion tool (i18next JSON to ICU catalog) is part of #1046 or its
  own issue.
- Whether a store may be declared outside the application root (a module-level `create` in a
  component library); the service scope says no, the React habit says yes.
