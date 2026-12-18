# ADR-116: Router and i18n completions: keyed blockers, typed query, unload guard, context/ordinal keys and the catalog commands

- Status: Implemented
- Date: 2026-12-09
- Area: app-framework
- Issues: #1528, #1529, #1530
- Evidence: [appfw_navigation_guard_tests.cpp](../tests/unit/appfw_navigation_guard_tests.cpp), [shim_router_guards_tests.cpp](../tests/unit/shim_router_guards_tests.cpp) and [codegen_catalog_cli_tests.cpp](../tests/unit/codegen_catalog_cli_tests.cpp) cover the router/i18n completions.
- Related: [ADR-105](ADR-105-router-guards-and-query.md), [ADR-106](ADR-106-i18n-shim-namespaces-typed-keys-defaults.md),
  [router shim spec](../docs/specs/router-shim-v1.md) sections 4.4 and 4.5,
  [store and i18n shims spec](../docs/specs/store-i18n-shims-v1.md) sections 4.3 to 4.5, [ADR-050](ADR-050) (termination vote)
- History: **Proposed** (issues #1528, #1529 and #1530; the choices under "Decision 6" are for the owner to confirm)

## Context

ADR-105 and ADR-106 delivered the first slices and listed what was open. A port of a form-heavy admin app still
hit these edges: two blockers on one screen released each other (the blocker was a flag, and each effect cleanup
cleared it), a condition had to be a bare name, the query had no types, defaults or multi-key write, the
unload guard needed the owner to build a second object, `t` took only literal keys and no `context` or ordinal
forms, and the catalog import had no command line.

## Decision

1. **Blockers are keyed holds.** `RouterService::set_block(key, when)` sets or clears the hold named `key`; the shim lowers
   `useBlocker(when)` to an effect that sets `Component.binding` to the condition and a cleanup that clears it. A first
   design (a counted `hold_block`/`release_block` pair) failed under test: a cleanup reads the current render's state, so it
   cannot tell whether the run it undoes held, and the count drifted. A key per blocker needs no such knowledge.
   `NavRouterService` blocks the controller while the manual `block(true)` flag or any key is set; `block(bool)` is kept
   (C++ owners, the ADR-105 tests). The condition is any expression, or a function `() => expr` that does not read its
   parameters; the effect depends on every name the condition reads. Two live instances of one component share
   their keys (the one that unmounts first clears the shared hold).
2. **The router service is the unload guard.** `NavRouterService` derives from `AppLifecycleObserver` and defers a
   termination request while the controller is blocking. One `attach_observer(RouterService::kServiceId, router)` in the
   composition root makes every `useBlocker` form protect the window close; `NavUnloadGuard` remains for a bare
   controller. No new TSX surface: the `beforeunload` equivalent is `useBlocker`.
3. **Typed query.** `useSearchParams<{ page: int; q: string; open: bool }>()` and/or a default object of literals
   declare the keys; `get` then yields the declared type (a new keyed `query_int` observable for `int`, string
   comparisons for `bool`), defaults replace an absent key, undeclared keys are rejected, writes convert back to
   text. `has(key)` is `get(key) !== ""`. `setSearchParams` takes one to four keys (`set_query`, `set_query2`..`4`) because a
   service call has no variadic form, and an optional `{ replace }` option that is accepted and ignored (the edit is
   always in place).
4. **Typed route params.** `useParams<"id" | "slug">()` and `useParams<{ id: string }>()` declare the params; a destructured
   name outside the type is an error and a non-string member is `TESSERA_SHIM_FORM` (a param is a string).
5. **i18n keys.** A template literal with one hole over a literal-union prop, and a `const` string, are keys known at
   build time and expand like the union prop of ADR-106. `context` suffixes the id (`key_ctx`, falling back to `key` when only
   that is catalogued); `ordinal: true` reads `key_ordinal`. The import builds `key_ordinal_*` as `selectordinal`
   and converts `{{n, number}}`, `datetime` and `time` formats to ICU `number`, `date`, `time` arguments.
6. **Catalog commands** of `tessera_codegen`: `--import-i18next FILE --ns NAME --catalog-out FILE` (merge, `--check`),
   `--extract-catalog` (append the defaults of uncatalogued `t(key, "Default")` calls as ICU patterns) and
   `--check-translations` (other locales' missing or extra keys, warnings, errors with `--strict-catalog`).
7. **Choices the owner should confirm.**
   a. The keyed hold keeps `block(bool)` as a separate manual flag rather than removing it; two live instances of one component share their keys.
   b. `has(key)` treats an empty value as absent (the observable carries no null).
   c. An invalid integer in a typed query reads 0, not the default (the default applies to an absent key only).
   d. `{ replace: false }` is accepted and does not push (history never grows from a query edit), differing from react-router.
   e. `--check-translations` is opt-in so a partial translation stays buildable; CI projects pass it with `--strict-catalog`.
   f. Namespace directories (`locales/en/common.json`) are imported by command, not discovered by the build, so the
      runtime catalog stays one flat file per locale.
   g. `Trans`, `I18nextProvider` and `returnObjects` remain unsupported; the notes sample uses none of the router forms
      (it has no form page) and only `t("key")`, so it is unchanged.

## Consequences

- `RouterService` gains pure virtuals (`set_block`, `set_query2`..`4`, `query_int`); the notes sample's wrapper
  forwards them. An app that substituted its own implementation must add them.
- `FrontEndOptions` gains the optional output `defaulted_catalog_keys`; no runtime or IR change for i18n.
- A function condition that reads the compared locations still has no form.

## Alternatives

- **Replace `block(bool)` by the keyed pair:** breaks every C++ caller for no gain.
- **A counted hold and release pair:** drifts, see decision 1; a per-instance owner id would need a runtime id the TSX cannot name.
- **Discover `<locale>/<ns>.json` in the build:** two catalog layouts to keep in sync with the runtime loader.
