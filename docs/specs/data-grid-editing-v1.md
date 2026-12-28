# DataGrid editing v1

Status: proposed with [ADR-156](../../decisions/ADR-156-data-grid-editing.md); **nothing here is
implemented**. It extends the inline editing of [DataGrid](components/DataGrid.md) (FR12) and reuses the
validators and issues of [`forms-and-validation-v1.md`](forms-and-validation-v1.md) and the conflict rules of
[`async-data-v1.md`](async-data-v1.md) section 8.1.

## 1. What exists and what is missing

`EditSession` tracks one open cell and its draft; the caller swaps a `TextInput` into the cell, Enter
commits and Escape cancels. Saving is the caller's work. `useMutation` refuses a second call of a method
while one is pending, so it cannot carry quick edits of several cells.

## 2. Parts

| Part | Owns |
|---|---|
| `GridEditor` (C++, `tessera_data_grid`) | The open editor, drafts, the save queue and each cell's state, keyed by row id and column |
| `GridEditDelegate` (the app's C++) | Validating and saving |
| `DataGridEditCell`, `DataGridEditDialog` | Presentation only |

The `GridEditor` is owned by the app (a developer class or service), not by a row, so a draft or a save
survives scrolling, sorting and paging. `DataGrid` itself gains no editing props.

## 3. Save behaviour

A cell is in one state:

```text
idle -> editing -> validating -> queued -> saving -> saved -> idle
                       |                      |-> failed
                       |-> invalid            |-> invalid | conflict
```

| Id | Rule |
|---|---|
| SV1 | A committed edit MUST NOT be refused or dropped because another save is pending. It is queued. |
| SV2 | Saves of one row MUST run one at a time, in commit order. Different rows save in parallel, up to `max_in_flight` (default 4). |
| SV3 | A newer edit of a queued cell replaces the queued value. An edit of a cell that is saving queues one more save; the request in flight is not cancelled. |
| SV4 | A save that fails MUST keep the typed value and offer retry and discard. |
| SV5 | There is no automatic retry. The app retries inside `save` if the write is idempotent. |
| SV6 | While a value is unsaved, a refresh of the rows MUST NOT overwrite what the cell shows. |
| SV7 | `has_unsaved()` reports queued, saving, failed, invalid and conflicted cells, so the app can guard a route change or window close. Discarding them is explicit. |
| SV8 | Each save carries the row version it started from. A conflict shows the server value beside the user's; the user keeps one. Nothing is overwritten silently. |
| SV9 | A result for a discarded edit is ignored (epoch). Logout or a tenant change discards every draft. |

## 4. Save policy and display

`SavePolicy` says **when** a committed value is sent:

| Value | Sends | Use |
|---|---|---|
| `cell` (default) | On each cell commit | Independent fields |
| `row` | When focus leaves the row, as one change | Fields that must agree |
| `manual` | On `save_all()` from a Save button; `discard_all()` drops | Batch review |

`SaveDisplay` says **what the cell shows** until the answer: `optimistic` (default: the new value with a
saving mark) or `confirmed` (the old value with a saving mark). A failure never silently reverts: the cell
shows the typed value marked failed, and discard restores the old one.

## 5. Validate and save: where the app plugs in

```cpp
struct CellChange { std::uint32_t column; std::string before, after; };
using RowKey = std::variant<std::int64_t, std::string>; // the app's own key (DataGrid section 9.4)
struct RowChange  { RowKey key; std::uint64_t base_version; std::vector<CellChange> cells; };

struct SavedRow   { std::uint64_t version; std::vector<CellChange> cells; }; // what the server holds

class GridEditDelegate {
public:
    // Immediate checks. No I/O.
    virtual std::vector<FormIssue> validate(const RowChange&) { return {}; }
    // Checks that need I/O, such as "is this code taken".
    virtual void validate_async(const RowChange&, CancellationToken, ValidateDone done) { done(Result<void>::ok()); }
    virtual void save(const RowChange&, CancellationToken, SaveDone done) = 0; // Result<SavedRow>
};
```

All calls are on the UI thread and MUST NOT block; each `done` is called exactly once. Values are text, as
in the generated form binding (forms section 9). `ValidateDone` takes a `Result<void>` and `SaveDone` a
`Result<SavedRow>` ([`result-v1.md`](result-v1.md)): `invalid`, `conflict` and `failed` are the cell states of
section 3. The `field` of a `ResultIssue` names the column; empty means the row.

| Id | Rule |
|---|---|
| VA1 | Order: the column's declared validators (the forms rule set), then `validate`, then `validate_async`, then `save`. An error stops the chain; a warning does not. |
| VA2 | A declared rule or `validate` error keeps the editor open (`EditOutcome::Rejected`) with the message. |
| VA3 | `validate_async` and `save` run after the editor closes; their errors mark the cell, and reopening it shows the draft and the message. |
| VA4 | A newer draft cancels the older async check; a stale result is discarded. |
| VA5 | An invalid cell MUST expose its message to assistive technology, not only a colour. |

## 6. Editing modes

The mode is presentation. Both use the same editor, delegate and rules.

| | Inline | Dialog |
|---|---|---|
| Opens with | Enter or F2 on a cell | A row action or `onActivate` |
| Edits | One cell | One row, in a `Dialog` with `Field`s |
| Commit | Enter; Escape cancels; blur does not save | The dialog's Save; Cancel or Escape discards |
| Save policy | `cell`, `row` or `manual` | Always one row change on Save |
| While saving | Editor closed, cell marked | Dialog stays open, Save disabled; closes on success |
| Failure | Cell marked, retry or discard | Dialog stays open with field errors |

`Dialog` has no way to disable its primary button today; the dialog mode needs that prop.

## 7. TSX surface

TSX reads a cell's `draft`, `state` and `message` by row id and column, and calls `begin`, `setDraft`,
`commit`, `cancel`, `retry` and `discard`. Text goes **into** these calls, so no string callback prop
([#1091](https://github.com/thnak/Tessera/issues/1091)) is needed. How the reads bind (a hook over the editor
or an observable) is compiler work and is not designed here.

## 8. Slices

1. `GridEditor` save queue and states, no UI (SV1 to SV9, tested with a fake delegate and `ManualClock`).
2. Validation chain (VA1 to VA4).
3. TSX binding and `DataGridEditCell`.
4. `DataGridEditDialog` and the `Dialog` prop.

## 9. Open questions

1. Are `cell` and `optimistic` the right defaults?
2. Should blur commit in inline mode? Proposed: no, as today.
3. Editors beyond text (number, select, date): which come first?
4. Adding and deleting rows are not covered. Are they needed with this?
