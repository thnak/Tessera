# Store and i18n shims v1 (`zustand`, `react-i18next`, `i18next`)

Status: draft; coverage tables, typings and diagnostics are implemented; the front end of the store
shim (#1045), the generated C++ store service (#1102) and the i18n lowering (#1046) are implemented. Issue #550, ADR-058 section 5 step 3. Rationale:
[`design/store-i18n-shims.md`](../design/store-i18n-shims.md). Package layout, the coverage-table format
and the `TESSERA_SHIM_*` diagnostics are those of [`router-shim-v1.md`](router-shim-v1.md) sections 1 and 2.

## 1. Packages

```json
{ "packages": [
  { "name": "zustand", "root": "packages/zustand", "version": "0.1.0" },
  { "name": "react-i18next", "root": "packages/react-i18next", "version": "0.1.0" },
  { "name": "i18next", "root": "packages/i18next", "version": "0.1.0" }
] }
```

Each root holds a `tessera-package.json` and an `index.d.ts` that declares only table names, each with an
`@status`. `i18next` is imported by name (`import { t } from "i18next"`): the default import is outside
the TSX subset (`TESSERA_JSX_SUBSET_IMPORT`).

## 2. Status of this version

Each name is **supported** (lowers today), **pending** (recognised; using it is
`TESSERA_SHIM_PENDING` with the form to write meanwhile) or **unsupported**. Nothing is emulated.
The `react-i18next`/`i18next` names of section 4 are **supported** (#1046). `create` is supported end to
end (#1045, #1102): the IR carries the store in its `stores` list ([`ir-v1.md`](ir-v1.md) section 2.3),
codegen writes the C++ class (`tessera::store::CartStore` in `CartStore.store.hpp`, next to the
component headers), and the preview seeds the store's observable with its initial state. The
composition root provides the store with `context.provide<tessera::store::CartStore>(store)`, built
from the window's `UpdateScheduler`. A store may be declared in one file and used from another
(`export const useCart = create<Cart>()(...)`, `import { useCart } from "./cart"`, also
`import { useCart as useBag }`; #1113), `create` may be imported under another name and still take its
type argument (#1115), and a selector of one field of a record store depends on that field's dirty bit
only (#1114).

## 3. `zustand` coverage table

| Name | Status | Form | Lowering |
|---|---|---|---|
| `create` | supported (#1045, #1102) | `create<T>()((set, get) => ({ ... }))`, curried, `T` a record type; state fields and action fields | a generated store service over `Observable<T>`: an IR `stores` entry and a C++ class |
| the hook `useX(selector)` | supported, front end (#1045) | selector is `(s) => s.a.b`, a field path | render-time read of one field, dependency known at compile time |
| `set(partial)`, `set((s) => partial)` | supported (#1045, #1102) | inside an action | the generated method assigns the written members of a copy of the state and sets the observable once per `set` |
| `get()` | supported (#1045, #1102) | inside an action | read of the state as it is when the `set` runs |
| `createStore`, `useStore` | unsupported | use `create` | none |
| `shallow`, `useShallow` | unsupported | selectors compare by value | none |
| `persist`, `devtools`, `immer`, `subscribeWithSelector` (any other export) | unsupported | Storage service; devtools protocol; none | none |

## 4. `react-i18next` and `i18next` coverage table

| Name | Status | Form | Lowering |
|---|---|---|---|
| `useTranslation` | supported | `const { t, i18n } = useTranslation();` (either member may be left out, a rename `{ t: tr }` is fine), no namespace argument, once per component | binds the built-in `LocaleService` and reads its `epoch_changed` observable |
| `t(key, values)` | supported | `key` a string literal; `values` an object literal of numbers and strings; `count` selects the plural; while rendering | the IR `message` expression ([`ir-v1-expr.md`](ir-v1-expr.md) section 4, [`message-format.md`](../design/message-format.md) section 5) depending on the locale epoch; `{{name}}` is ICU `{name}` |
| `changeLanguage(tag)`, `i18n.changeLanguage(tag)` | supported | one string; handler or effect only | `LocaleService::change_language` (`set_requests({tag})`) as a service call |
| `Trans`, `withTranslation` | unsupported | `t()` with values | none |
| `I18nextProvider`, `initReactI18next` | unsupported | the app root configures the service | none |
| `init`, `use`, `createInstance` | unsupported | catalog is a build input (i18n-v1); plugins do not run (ADR-024) | none |

A non-literal key, a namespace-prefixed key (`ns:key`), an empty key, a third argument (a default value or
options), a values argument that is not an object literal of numbers and strings (a boolean, a nested
object, a duplicate name), `t` or `changeLanguage` used as a value, `t` inside a handler or an effect,
`changeLanguage` while rendering, an argument to `useTranslation` (a namespace), a pattern with a member
other than `t` and `i18n`, any other use of `i18n` (`i18n.language`, passed as a value), and any of it inside a
custom hook are `TESSERA_SHIM_FORM`.

### 4.1 What the pass writes

The shim pass (`shim_i18n.cpp`) rewrites each component that uses `t` or `changeLanguage` into ordinary
subset code, so the rules, lowering and codegen see no new syntax except one call spelling:

```tsx
const i18nLocaleService = useService<LocaleService>();                  // built-in service, no manifest
const i18nLocaleEpoch = useObservable(i18nLocaleService.epoch_changed); // only when `t` is used
tesseraMessage("greeting", i18nLocaleEpoch, { name })                   // lowered to the IR `message`
i18nLocaleService.change_language("fr")                                 // a `callService` action
```

`LocaleService` is a built-in interface like `RouterService` (`builtin_services.hpp`): `change_language`
is the method, `epoch_changed` an `Observable<int>` that advances exactly when `LocaleService::epoch()`
does. A locale change therefore marks the epoch's dirty bit and every `t` read of the component
re-renders once; an unchanged request advances nothing and schedules nothing. The generated C++ reads
`LocaleService::message(service, key, {args})`: catalog lookup through the fallback chain, then the ICU
MessageFormat engine, and the visible key on a miss, a malformed pattern or a read before attach.

### 4.2 Not covered yet

- **Catalog membership** is checked when the front end is given the default locale's key set
  (`FrontEndOptions::catalog_keys`; `tessera_codegen --catalog FILE`, a flat JSON object of message id to ICU
  pattern, i18n-v1 section 8.1): a `t("key")` outside it is `TESSERA_SHIM_FORM` naming the three nearest keys.
  Without the input the key is only checked to be a literal. Deriving the file from `tessera.json` is #1108;
  the unused-key report and the evaluator preview text are #1105.
- **CLDR plural rules.** The built-in table of `message-format.md` section 3 decides the plural category; a language outside it has only `other` until the ICU data pack is wired in.
- **The designer preview** shows the key of a message (the evaluator has no catalog).
- `t` in a handler or an effect (#1106), `i18n.language` and CLDR plural rules (#1107), `Trans`.

## 5. Package manifest examples

`packages/zustand/tessera-package.json` is `{ "name": "zustand", "version": "0.1.0" }`; the version rules
and the `^` caret form are those of [`package-manifest-v1.md`](package-manifest-v1.md).

## 6. Tests

`tests/unit/shim_router_tests.cpp` (`test_the_coverage_table_diagnostics`) has one case per status for
each package: `persist`, `Trans` and `init` are unsupported, with the hint naming
the replacement. The port-check class table lists the three specifiers as class B
(`tools/port-check/port_check_tests.cpp`). `tests/unit/shim_i18n_tests.cpp` has one test per covered
i18n API (`useTranslation` with `i18n`, the catalog key check, `t` with values and `count`, aliases, `changeLanguage` in a handler and an
effect, the IR validation, the evaluator and the generated base) and one case per rejected form;
`codegen_i18n_tsx_runtime` compiles the generated base and switches a real `LocaleService`'s language.
`tests/unit/shim_store_tests.cpp` covers the store declaration, both selector forms, the lowering to a
service requirement and an observable, the IR `stores` list and its generated header, and every
rejected form; `codegen_store_tsx_runtime` compiles the generated class and a component against a real
`UpdateScheduler` and drives the actions; `scene_canvas_store` checks the preview's seeded state.
