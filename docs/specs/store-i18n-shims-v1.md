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

Each name is **supported** (lowers today) or **unsupported**. Nothing is emulated.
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
| `persist`, `devtools`, `immer`, `subscribeWithSelector` (any other export) | unsupported | `appfw::Persist<Store>` over the Storage service ([storage-module.md](../design/storage-module.md) section 12); devtools protocol; none | none |

## 4. `react-i18next` and `i18next` coverage table

| Name | Status | Form | Lowering |
|---|---|---|---|
| `useTranslation` | supported | `const { t, i18n } = useTranslation();` (either member may be left out, a rename `{ t: tr }` is fine), no namespace argument, once per component | binds the built-in `LocaleService`; reads its `epoch_changed` observable when `t` renders and its `language_changed` observable when `i18n.language` is read |
| `t(key, values)` | supported | `key` a string literal; `values` an object literal of numbers and strings; `count` selects the plural; while rendering, in a handler or in an effect | the IR `message` expression ([`ir-v1-expr.md`](ir-v1-expr.md) section 4, [`message-format.md`](../design/message-format.md) section 5); a render read depends on the locale epoch, a handler or effect read formats the locale at that moment; `{{name}}` is ICU `{name}` |
| `i18n.language` | supported | read like a value (render, handler or effect) | the `language_changed` string observable of `LocaleService`: the resolved language tag, repainted when the language changes |
| `changeLanguage(tag)`, `i18n.changeLanguage(tag)` | supported | one string; handler or effect only | `LocaleService::change_language` (`set_requests({tag})`) as a service call |
| `Trans`, `withTranslation` | unsupported | `t()` with values | none |
| `I18nextProvider`, `initReactI18next` | unsupported | the app root configures the service | none |
| `init`, `use`, `createInstance` | unsupported | catalog is a build input (i18n-v1); plugins do not run (ADR-024) | none |

A key that is neither a literal nor a prop typed as a union of literals (section 4.3), an empty key, a key with two `:`, an unsupported option (4.3), more than two arguments after the key, a values argument that is not an object literal of numbers and strings (a boolean, a nested
object, a duplicate name; a field of a record-typed value is a number or string like any other read,
issue #1245), `t` or `changeLanguage` used as a value, `changeLanguage` while rendering, an
argument to `useTranslation` that is not a namespace literal or an array of them, a pattern with a member other than `t` and `i18n`, any other
use of `i18n` (a member other than `language` and `changeLanguage`, `i18n` passed as a value), and any of it
inside a custom hook are `TESSERA_SHIM_FORM`.

### 4.1 What the pass writes

The shim pass (`shim_i18n.cpp`) rewrites each component that uses `t` or `changeLanguage` into ordinary
subset code, so the rules, lowering and codegen see no new syntax except one call spelling:

```tsx
const i18nLocaleService = useService<LocaleService>();                  // built-in service, no manifest
const i18nLocaleEpoch = useObservable(i18nLocaleService.epoch_changed); // only when `t` renders
const i18nLocaleLanguage = useObservable(i18nLocaleService.language_changed); // `i18n.language`
tesseraMessage("greeting", i18nLocaleEpoch, { name })                   // lowered to the IR `message`
tesseraMessage("saved", { name })                                       // `t` in a handler or effect
i18nLocaleService.change_language("fr")                                 // a `callService` action
```

`LocaleService` is a built-in interface like `RouterService` (`builtin_services.hpp`): `change_language`
is the method, `epoch_changed` an `Observable<int>` that advances exactly when `LocaleService::epoch()`
does, and `language_changed` an `Observable<std::string>` of the resolved language tag. A locale change therefore marks the epoch's dirty bit and every `t` read of the component
re-renders once; an unchanged request advances nothing and schedules nothing. The generated C++ reads
`LocaleService::message(service, key, {args})`: catalog lookup through the fallback chain, then the ICU
MessageFormat engine, and the visible key on a miss, a malformed pattern or a read before attach.

### 4.2 The catalog input and what is not covered

- **Catalog membership** is checked when the front end is given the default locale's key set
  (`FrontEndOptions::catalog_keys`, a flat JSON object of message id to ICU pattern, i18n-v1
  section 8.1): a `t("key")` outside it is `TESSERA_SHIM_FORM` naming the three nearest keys, in a
  handler or an effect as well as in a render. `tessera_codegen` takes the file from `--catalog FILE`,
  else from `tessera.json`: `<i18n.catalogDir>/<i18n.defaultLocale>.json` under the project root
  (defaults `locales` and `en-US`, [`project-config-v1.md`](project-config-v1.md)) when that file
  exists; a missing derived file leaves the keys unchecked, a malformed one is an error. A
  `base_dir` run of `tessera-mcp` derives it the same way, since it goes through the same driver.
- **Unused keys.** The shim pass reports every key a `t("key")` reads
  (`FrontEndOptions::used_catalog_keys`); after the run `tessera_codegen` reports each catalog key
  never read as `TESSERA_I18N_UNUSED_KEY`, a warning, or an error with `--strict-catalog`
  (i18n-v1 section 8.1 makes unused keys a CI failure; a run that compiles part of a project would
  report keys used elsewhere, so the warning is the default).
- **Plural rules** are the code table of [`message-format.md`](../design/message-format.md) section 3
  (CLDR cardinal rules for about fifty languages, ordinals for en, fr, sv, it, hu, vi, ro, ms);
  a language outside it has only `other` until the ICU data pack is wired in.
- **The evaluator** returns the visible message id for a `message` read unless the host installs
  `Evaluator::set_message_resolver`. The designer's in-memory path installs one (#1105, #1120):
  `ProjectInput::catalog` and `catalog_locale` (staged by `tessera_project_set_catalog(text, locale)`
  in the diagnostics, scene and canvas modules, from the studio's `ProjectSnapshot.catalog`) are parsed
  by `PreviewMessages` (`tools/codegen/scene_messages.cpp`) with the same `appfw::ParsedMessage` the
  runtime formats with, so the preview shows the default-locale text (plural rules of the catalog's
  language). The same staged text gives the `ProjectWalk` its key set, so `diagnose_project` and the
  scene evaluation apply the key check above; a catalog that is not a flat JSON object is one error
  naming it, and a pattern that does not parse keeps showing its key. No staged catalog means no
  key check and the visible key. The studio classifies `<i18n.catalogDir>/<i18n.defaultLocale>.json`
  and every other `<i18n.catalogDir>/<locale>.json` as the `catalog` file kind (text, editable, #1202; a
  keystroke in one restarts the preview, which re-reads the picked locale's buffer). An unknown key stops the walk with the expansion's own
  record in the diagnostics document (its `TESSERA_SHIM_*` code and span, #1194), as `tessera_codegen` prints it.
  **Unused keys in the designer (#1197).** With `ProjectInput::catalog_path` staged
  (`tessera_project_set_catalog_path(path)`, from `ProjectSnapshot.catalog.path`), `diagnose_project` of a
  project that otherwise compiles parses EVERY staged source (not only the entry's reachable files) with
  `FrontEndOptions::used_catalog_keys` and reports each catalog key no source reads as a `TESSERA_I18N_UNUSED_KEY`
  warning spanned at the key's member of the catalog file. Each source is parsed as the walk parses it (imported
  enum and `as const` namespaces seeded, #1202). A source that does not parse even so suppresses the report
  until it parses again, and with no `catalog_path`, an error elsewhere, or every key used the document is what
  it was before.
- **Locale picker (#1197).** The studio lists every `<i18n.catalogDir>/<locale>.json` (`catalogLocalesOf`) in
  `Run > Preview Locale` (command `run.locale`, shown with two or more). A pick stages that catalog as
  `ProjectInput::preview_catalog` / `preview_locale` (`tessera_project_set_preview_catalog(text, locale)`):
  `PreviewMessages::create(catalog, locale, fallback)` formats with the picked locale's patterns and plural
  rules and falls back to the default catalog's text for a key it lacks (the runtime's fallback chain). The key
  check and the unused-key report always read the default catalog, so a partial translation is not an error.
  The pick is page state, reset when another project is loaded. `scripts/ci/workbench_i18n.mjs` (a Pages workflow step, #1207) drives all of it in
  a real browser (the pattern text in the Scene view, the menu, the unused-key row, the key-error row that jumps to
  the `t()` call); it is developer-run like the other `workbench_*` probes and skips without the Wasm modules.
- `Trans` and `withTranslation` stay unsupported.

### 4.3 Namespaces, typed keys, default values (ADR-106, #1530)

- **Namespaces.** The flat id of `ns:key` is `ns.key`; `useTranslation("ns")` (or an array of literals, first one used) sets the namespace of unprefixed keys, and the `{ ns: "x" }` option overrides it per call. A key with no namespace anywhere keeps its id.
- **Typed keys.** `t(labelKey)` / `t(props.labelKey)` where the prop is declared `"a" | "b"` (inline or alias) lowers to a conditional chain of one `message` per literal; every literal is catalog-checked and counted as a used key; at most 64 alternatives. (ADR-116) Dynamic keys follow the same rule: a template literal with exactly one hole that is such a prop, `t(\`status.\${status}\`)`, expands to one message per literal of the union (`status.open`, `status.closed`), each checked and counted; a `const` string, module-level or in the component, is the key it holds (enums and `as const` members are already literals by the parser). Any other computed key stays `TESSERA_SHIM_FORM`.
- **Forms of `t`.** `t(key)`, `t(key, values)`, `t(key, "Default")`, `t(key, "Default", values)`, `t(key, values, "Default")`; `values` may carry the options `ns` and `defaultValue` (string literals), `context` (a string literal, ADR-116) and `ordinal` (a boolean literal, ADR-116). A `context` suffixes the id, `key_male` (the catalog is flat, so i18next's `key_context` files import as they are); when the catalog is known and lacks `key_male` but has `key`, the call reads `key`, as i18next falls back. `ordinal: true` reads `key_ordinal`, which the import builds as a `selectordinal` message from `key_ordinal_one|two|few|other`. `returnObjects`, `lng`, `lngs`, `fallbackLng`, `replace`, `interpolation`, `postProcess`, `joinArrays`, `ordinal`, `keySeparator`, `nsSeparator` are `TESSERA_SHIM_FORM`.
- **Default value.** When the catalog is known and lacks the id, the call is the default text (a literal, or a template when it has `{{name}}` placeholders over the values); a catalog hit reads the catalog and ignores the default; with no catalog the id is read as a message.

### 4.4 Importing an i18next catalog

`jsx::import_i18next(json, ns, error)` (`i18next_import.hpp`) converts one i18next namespace file to the flat catalog of section 4.2: nested objects flatten with `.` under the `ns.` prefix, `{{name}}` becomes `{name}`, `key_zero|one|two|few|many|other` siblings fuse into `{count, plural, ...}` (a `count` placeholder becomes `#`), braces and apostrophes are ICU-quoted; non-strings, arrays, custom formats and plural groups without `_other` are skipped or dropped with a note. (ADR-116) `{{n, number}}`, `{{d, datetime}}` and `{{t, time}}` become the ICU arguments `{n, number}`, `{d, date}` and `{t, time}`; `key_ordinal_one|two|few|many|other` siblings fuse into `key_ordinal` as `{count, selectordinal, ...}`, which `t("key", { ordinal: true, count })` reads. Tests: `shim_i18n_ns`, `i18next_import`.

### 4.5 Catalog commands of `tessera_codegen` (ADR-116)

The CLI wires the catalog of section 4.2 into three commands; none needs a new project file.

- `--import-i18next FILE --ns NAME --catalog-out FILE` converts one i18next resource file with section 4.4 and **merges** it into the catalog file (existing ids stay, imported ids win, ids sorted, one member per line). It needs no input `.tsx` and no `--out`; notes about what was dropped print as `note:` lines; `--check` writes nothing and exits 1 when the file would change; a file that is not a JSON object exits 2. A project with `locales/en/common.json` runs it once per namespace file.
- `--extract-catalog` (with a normal run) appends every `t("key", "Default")` whose key the catalog lacks to the default-locale catalog (`--catalog`, else `<i18n.catalogDir>/<i18n.defaultLocale>.json`, created when absent), the default converted to its ICU pattern (`{{name}}` to `{name}`). A key without a default is still the error of section 4.2, and an existing message is never overwritten. The build already read the default as text, so extraction is how the text reaches the translators.
- `--check-translations` compares each other `i18n.locales` catalog (`<catalogDir>/<tag>.json`) with the default one after a clean run: a key the file lacks is `TESSERA_I18N_MISSING_TRANSLATION`, a file that is missing altogether the same, a key the default lacks `TESSERA_I18N_EXTRA_KEY`; warnings, errors with `--strict-catalog`. It is a flag, not the default, so a partial translation stays buildable.

Tests: `codegen_catalog_cli`, `codegen_i18n_tsx_runtime` (the namespace, const key, context, ordinal and `ns:key` reads over a real `LocaleService`).

## 5. Package manifest examples

`packages/zustand/tessera-package.json` is `{ "name": "zustand", "version": "0.1.0" }`; the version rules
and the `^` caret form are those of [`package-manifest-v1.md`](package-manifest-v1.md).

## 6. Tests

`tests/unit/shim_router_tests.cpp` (`test_the_coverage_table_diagnostics`) has one case per status for
each package: `persist`, `Trans` and `init` are unsupported, with the hint naming
the replacement. The port-check class table lists the three specifiers as class B
(`tools/port-check/port_check_tests.cpp`). `tests/unit/shim_i18n_tests.cpp` has one test per covered
i18n API (`useTranslation` with `i18n`, the catalog key check and the used-key collection, `t` with values and `count`, `t` in a handler and an effect, `i18n.language`, aliases, `changeLanguage` in a handler and an
effect, the IR validation, the evaluator and the generated base) and one case per rejected form;
`codegen_i18n_tsx_runtime` compiles the generated base and switches a real `LocaleService`'s language; `codegen_catalog_cli` (`tests/unit/codegen_catalog_cli_tests.cpp`) runs the CLI over a project for the derived catalog, `--catalog`, `--strict-catalog`, the rejected `i18n` configuration, `--import-i18next`, `--extract-catalog` and `--check-translations`.
`tests/unit/shim_store_tests.cpp` covers the store declaration, both selector forms, the lowering to a
service requirement and an observable, the IR `stores` list and its generated header, and every
rejected form; `codegen_store_tsx_runtime` compiles the generated class and a component against a real
`UpdateScheduler` and drives the actions; `scene_canvas_store` checks the preview's seeded state.