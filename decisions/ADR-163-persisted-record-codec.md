# ADR-163: Persisted records and lists: the generated JSON codec and what survives a new app version

- Status: Proposed
- Date: 2026-12-30
- Area: app-framework
- Issues: #1527
- Evidence: [state_record_codec.hpp](../include/tessera/appfw/state_record_codec.hpp), [emit_state_codecs.cpp](../src/compiler/codegen/src/module/emit_state_codecs.cpp) and [persist_tests.cpp](../tests/unit/dom_tsx/persist_tests.cpp) implement and test it.
- Related: [ADR-118](ADR-118-persisted-state-use-storage.md) (`useStorageJson`, which left records and lists to this slice),
  [dom-substitutes-v1.md](../docs/specs/dom-substitutes-v1.md) section 11.1 (the normative rules)

## Context

`useStorageJson` persisted scalars only. A record or list needs a codec per type and an answer to what happens to stored
data when the app's type changes. The stored data is the user's, so a wrong answer loses it, and it is hard to change once
apps have shipped.

## Decision

1. **Codecs are generated, the rules are not.** Codegen emits one encoder and one decoder per persisted record, beside its
   struct; `state_record_codec.hpp` holds scalars, lists, nullables, limits and versioning. No RTTI, no reflection.
2. **No version number and no migration hook.** The type's shape is the contract. A missing member keeps the default, an
   unknown one is ignored, and any other mismatch rejects the whole value.
3. **A load that would lose data copies the original first**, to `bak.<escaped key>`. A rejected value and a lossy one
   (unknown member, `null` where none is allowed) are both copied; the cell stays usable and writes go to the normal entry.
4. **Scalars are unchanged on disk.** `string`, `int`, `float`, `double` and `bool` cells keep their decoder and bytes; a
   scalar that does not parse is now counted and copied like a record.

## Consequences

- Adding a field is free. Removing or renaming one keeps the old text in one backup, which the framework never reads and
  which the next lossy load replaces. An app cannot yet migrate from it.
- One wrong element rejects a whole list: predictable, never half loaded, and the list is in the backup.
- A rejected value is not overwritten until the user changes the state; then the new value wins the live entry.
- `tessera_appfw_storage` now links `tessera_harness` (the strict JSON decoder) publicly.

## Alternatives

- **A `version` envelope with a developer migration function.** Changes the scalar format or splits it in two, and needs a
  TSX surface for the function. It can be added later: the current text is the unversioned case.
- **Keep unknown members and write them back.** A downgrade would then lose nothing, but every struct would carry an opaque
  blob, and members of list elements cannot be matched after the list is edited.
- **Per-member fallback on a type mismatch.** Loads more, but the next write silently replaces what did not load with
  defaults, and a half-read value is harder to reason about than the default.
- **Refuse writes after a rejection.** Keeps the entry intact, but the user's new changes are silently not saved.
