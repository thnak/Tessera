Evidence for the two ADR spikes; no front-end or runtime code changes.

## #660 React port corpus (ADR-066)
- 43 hand-written components in `tests/fixtures/corpus/react-port/` (no third-party code), `scripts/corpus_react_port.py` (wraps the existing `tessera_corpus_measure`; not a CI test), note `docs/design/react-port-corpus-measurement.md`.
- Front end accepts **15 of 43 (34.9%)**; whole pipeline **2 of 43 (4.7%)**. With `number` rewritten to `int` (sensitivity run, the owner's `TESSERA_JSX_TYPE_NUMBER` decision stands): 22 of 43 (51.2%) / 4 of 43.
- Top rejections as written: `TESSERA_JSX_TYPE_NUMBER` 13 (11 files), `TESSERA_JSX_PARSE_UNEXPECTED_TOKEN` 9, `SUBSET_STATEMENT` 3, `PARSE_MISSING_SEMICOLON` 3, `SUBSET_MUTATION` 3, ...
- ADR-066 item 6 gets a recommended step 1b (type-grammar gaps: qualified names, `as const`, rest/array spread; then function values such as `setN(prev => prev + 1)`); `react-core-coverage.md` gets rows for rejections it did not list. Small counts, author-written corpus: a recommendation, not a ranking. ADR stays Proposed.

## #661 Suspense and transition spike (ADR-067)
The spike itself was already on main (#713). Re-verified on Windows (vs2026) and Linux (GCC 15.2, ci preset): `pending_model`, `codegen_pending`, `codegen_pending_runtime`, `codegen_pending_parity` pass. ADR-067 now records the GCC result and the data-store gaps (`Stale` never produced, no `suspends()` predicate, no allocation-free sync read, store unreachable from generated components). ADR stays Proposed.

## Verification
gates.py 15/15.

Does not close #655-#657 or #651-#654; the owner Accepts or amends the ADRs.

Closes #660, #661 (the spikes: evidence is appended to ADR-066 and ADR-067, which stay Proposed).

🤖 Generated with [Claude Code](https://claude.com/claude-code)