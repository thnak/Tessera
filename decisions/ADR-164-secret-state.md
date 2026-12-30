# ADR-164: State a secure text field fills is secret and is never serialized

- Status: Accepted
- Date: 2026-12-30
- Area: compiler
- Issues: #1130, #1095
- Evidence: [secret_state.cpp](../src/compiler/ir/src/secret_state.cpp) marks the IR, and [secret_state_tests.cpp](../tests/unit/secret_state_tests.cpp) checks every output named below.
- Related: [dev-tool.md](../docs/guides/dev-tool.md#state), [ADR-118](ADR-118-persisted-state-use-storage.md)

## Context

A `secure` field is masked on screen, but its value is ordinary component state. The preview `state()`,
`snapshot_state()`, the saved-state record, the dev session's state files and the mock trace would all
hold the password, some of them on disk.

## Decision

The owner decided that such state is secret. The compiler derives the mark from the IR
(`annotate_secrets`, never serialized) and every serializer honors it.

**Sources.** The `value` and `defaultValue` of a `TextInput`/`TextArea` whose `secure` can be on, the
parameter of its `onChange`/`onSubmit` handler, and `onValidate` of a `Field` around such a widget. Any
non-literal `secure` counts, so a reveal toggle never unmarks. A `secure={prop}` is off only when
every instance leaves that prop literally false (`PinInput` without `mask`); one masked instance marks
the component's cells for all of them.

**Flow.** Forward through setters, ternary branches, concatenation and templates, call results other
than `length`, `includes`, `indexOf`, `startsWith` and `endsWith`, list values, record updates, loop
items, component props, callback props and context providers. Backward only from a secure field's
value (and a secret cell's initializer) into what it copies, including the caller's prop expression.

**Effects.**

| Output | Secret cells |
|--------|--------------|
| preview `state()`, `snapshot_state()`, `SavedStateRecord` | omitted |
| hot reload carry, dev `state.save`/`state.list` | omitted; a restore leaves the initial value, also for an older file |
| dev state `storage` and `route` | a secret cell's key, and any entry holding a remembered secret, omitted |
| mock trace, mock session state, mock diagnostics | marked arguments and later echoes replaced |
| tree snapshots, `tessera_tsx` node text | text of a marked node masked |
| form-bound secure `Field` | the value is not handed to the `Field`, so no status line echoes it |

A secret written through `useStorage` is the app's own write: it is kept, and
`TESSERA_STATE_SECRET_PERSISTED` reports it (codegen and the dev session).

## Consequences

- After a reload, a saved-state load or a process restart, the field is empty.
- The rule over-omits where one component is used both masked and unmasked.
- **Not tracked:** developer C++ (`bind::` handlers, services, stores and their persistence, controller
  values), service and resource results, `fetch`, `setValue`-style code that reads a field through a ref,
  `KeyEvent.key`, what a secret reveals without carrying it (length, comparisons, arithmetic), a
  secret flowing backward through a setter, and clipboard reads before they reach a secure field.
- Marked text is masked in dumps only. The app still shows what it chooses to show on screen.

## Alternatives

- **Redact by value at each output.** It needs no analysis, but a one-character PIN cell would blank
  unrelated values and a derived copy would slip through. It is used only for echoes the trace receives.
- **Serialize the mark in the IR.** It would change the IR format for something every consumer can derive.
