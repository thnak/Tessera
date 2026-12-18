# ADR-106: The i18n shim gains namespaces, literal-union keys, default values and an i18next catalog import

- Status: Implemented
- Date: 2026-12-08
- Area: app-framework
- Issues: #1530
- Evidence: [shim_i18n_ns_tests.cpp](../tests/unit/shim_i18n_ns_tests.cpp), [i18next_import.cpp](../src/compiler/analyzer/src/i18next_import.cpp) and the i18n shim implement namespaces, typed keys, defaults and import.
- Related: [store and i18n shims spec](../docs/specs/store-i18n-shims-v1.md) (sections 4.3, 4.4),
  [ADR-058](ADR-058-react-vite-port-compatibility-tiers.md), [i18n spec](../docs/specs/i18n-v1.md),
  [message format](../docs/design/message-format.md)
- History: **Proposed** (issue #1530; decisions below for the owner to confirm)

## Context

`t()` took one literal flat key and an optional scalar values object. A port of a large React admin app
(#1530) uses `ns:key`, `useTranslation("ns")`, `labelKey` props whose keys are chosen by the caller,
default values and i18next's flattened JSON files. The runtime has one flat message catalog
(`message id -> ICU pattern`) and no JS: whatever the shim accepts must be decided at build time.

## Decision

1. **A namespace is a dotted prefix of the flat id.** `t("common:save")`, `t("save", { ns: "common" })`
   and `t("save")` under `useTranslation("common")` are all the id `common.save`. With no namespace the id
   is the key unchanged, so existing catalogs keep working. `useTranslation(["a", "b"])` accepts an array
   of literals but only the first is read: i18next's fallback across namespaces is not emulated.
2. **Typed keys expand at compile time.** A key that is a prop (`labelKey` of a destructured parameter, or
   `props.labelKey`) whose declared type is a union of string literals (inline, or through aliases) lowers
   to a conditional chain with one catalog message per literal (`k === "a" ? M(a) : M(b)`); each literal is
   checked against the catalog and counted as a used key. More than 64 alternatives is an error (the chain's
   height is bounded by the front end's nesting limit). Any other non-literal key stays an error, now with
   the hint.
3. **Default values are build-time text.** `t(key, "Default")`, `t(key, "Default", values)`,
   `t(key, values, "Default")` and `{ defaultValue }` give a default. If the catalog is known and lacks the
   key, the call lowers to the default as a string literal (`{{name}}` placeholders become a template over
   the values); otherwise the catalog message is read and the default is ignored. With no catalog given the
   key is unchecked and read as a message, as before. A missing key without a default is still an error.
4. **Options.** `ns`, `defaultValue` and `count` are understood; other names are interpolation values;
   `context`, `returnObjects`, `lng`, `lngs`, `fallbackLng`, `replace`, `interpolation`, `postProcess`,
   `joinArrays`, `ordinal`, `keySeparator`, `nsSeparator` are `TESSERA_SHIM_FORM` (no emulation).
5. **Catalog import.** `import_i18next(json, ns)` converts one i18next resource file to the flat catalog:
   nested objects flatten, the namespace prefixes ids, `{{x}}` becomes `{x}`, `key_one/_other` plural
   siblings fuse into a plural message (`count` becomes `#`), braces and apostrophes are quoted for ICU, and
   what cannot convert is skipped with a note.

## Consequences

- No runtime change: everything is resolved by the shim pass; the IR and codegen see the same
  `message` expression.
- A default value hides a missing catalog key at build time; the unused/missing-key gates still see the
  keys that are read from the catalog.
- Not covered (follow-ups): `Trans`, `I18nextProvider`, `returnObjects`, per-namespace fallback.
  Done in ADR-116: `context` and `ordinal`, template and `const` keys, ICU number/date/time formats on import, and the CLI wiring
  (`--import-i18next`, `--extract-catalog`, `--check-translations`).
