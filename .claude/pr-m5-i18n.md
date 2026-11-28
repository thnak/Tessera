# i18n: ICU MessageFormat slice and the catalog-message IR read

## What changed

- `include/tessera/appfw/message_format.hpp`, `src/appfw/message_format*.cpp`: ICU MessageFormat subset (arguments, `number`, `plural` with `=N`/`offset`/`#`, `selectordinal`, `select`, nesting, apostrophes). Parsed once, bounded (depth 16, 1024 nodes, 8 KiB), errors as values.
- `plural_rules.*`: CLDR cardinal rules for en/de/nl/sv/it/fi/et/ca/es, tr/hu/el/bg/nb, fr/pt, ru/uk/pl, cs/sk, ar and one-form languages; en ordinals; unknown language is `other`.
- `MessageCatalog`: every pattern parsed at `create` (`I18nErrorCode::MalformedMessage`), `format()` with the same fallback chain, `format_errors` diagnostic; `LocaleService::format`.
- IR: `ExprKind::Message` / `make_message` (id + named args), validation, JSON writer, read collector, text type. Additive, `irVersion` stays 1. Pure evaluator and codegen refuse it with a diagnostic.
- Docs: `docs/design/message-format.md` (new, indexed by folding into an existing README line), `ir-v1-expr.md` row, public-api baseline (+11 additive lines).

## Verification

- `appfw_i18n` (new `appfw_i18n_format_tests.cpp`), `ir_construct`, `ir_json`, `ir_eval`, codegen, lowering, shim tests pass on vs2026 Release (codegen_cli family with TEMP inside the repo).
- `python -B scripts/gates.py --quiet`: 15/15. clang-format 22.1.3 on all changed C++ files.
- GCC 15.2 on thnak-server: engine compiles with `-Wall -Wextra -Werror` and a smoke driver runs.

## What is left

- Codegen emission of `message` needs a LocaleService binding in the generated base, then the `t()`/`useTranslation`/`changeLanguage` lowering and per-API tests: stays in #1046 (commented, not closed).
- Date/time/currency/number styles, locale grouping, plural `many` for es/fr/pt: #1084.

Refs #1046
Refs #195
