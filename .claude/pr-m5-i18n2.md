## i18n: ICU MessageFormat plural/select subset (#195 follow-up, unblocks #1046)

### What changed
- `include/tessera/appfw/i18n_message_format.hpp`, `src/appfw/i18n_message_format.cpp`: `CompiledMessage::compile/format` and `format_message(catalog, id, locale, args, rules)`. Supports `{name}`, `plural` (exact `=N`, `offset:`, `#`), `selectordinal`, `select`, bounded nesting (8), ICU apostrophe quoting. `number`/`date` types, missing `other`, duplicate/malformed cases, bad offsets are compile errors; missing args and type mismatches are error values (never throw).
- Plural categories come from an injected `PluralRules` seam (fake in tests; null rules mean exact match then `other`). No second plural engine; the ICU-backed rules stay with the ICU data pack slice.
- `format_message` goes through the catalog fallback chain; an unparsable pattern or failed format shows the visible id (same contract as a missing key).
- Tests: `tests/unit/appfw_i18n_message_format_tests.cpp` (registered in `appfw_i18n`), docs in `docs/design/services/i18n.md`, AGENTS.md note, public-api baseline +9.

### Verification
- `appfw_i18n` passes on vs2026 Release; GCC 15 (thnak-server) -Wall -Wextra -Werror build of the module plus a smoke run is clean.
- `python -B scripts/gates.py --quiet` 15/15; clang-format 22.1.3 applied.

### What is left
- Number/date/currency formatting and ICU-backed `PluralRules` (need the ICU data pack); catalog generator; the IR text-from-catalog expression for the i18next shim (#1046).

Refs #195, Refs #1046
