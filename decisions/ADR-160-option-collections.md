# ADR-160: Option lists report the query, select by id and share one virtualized listbox

- Status: Accepted
- Date: 2026-12-28
- Area: components
- Issues: none
- Evidence: owner decision, 2026-12-28 (selection by a developer-named key field of primitive type, `TransferList` in the first round). [Typeahead.tsx](../packages/tessera-ui/Typeahead.tsx) takes string options, reports a position, filters locally and exposes no query callback.
- Related: [ADR-064](ADR-064-astryx-style-component-system.md), [ADR-154](ADR-154-async-status-timing-progress-hooks.md); spec [option-collections-v1](../docs/specs/option-collections-v1.md).

## Context

The owner asked about search boxes, single and multiple selection and virtualization for them. The current
components work for short local lists only.

## Decision

1. Searching components forward the input's change event and can turn local filtering off.
2. The developer passes records and names the key and label fields. Selection is by key, an integer or a
   string, inferred from the field. This enables the string callback payload of #1091.
3. The selection components share one virtualized `OptionList`.
4. `DataGrid` and grid editing accept string row keys as well as integers.

## Consequences

- Server search and large lists become possible.
- `value` and `onChange` change meaning, which breaks current callers.
- The compiler gains a call-site projection and a `callback<string>` payload.
- Keyboard focus over a virtual list has to be built first.

## Alternatives

- Add `VirtualList` to each component separately. Rejected: the same keyboard and selection work many times.
- Require an `int` id in every record. Rejected: string and GUID ids are normal in server data.
- Keep positions and remap them when results change. Rejected: a selected item absent from the results has
  no position.
