# ICU MessageFormat and the catalog-message IR read

Status: slice 1 (the engine) and slice 2 (the IR expression) built; the `t()` lowering (#1046) and its
codegen are built. Normative inputs: [`i18n-v1.md`](../specs/i18n-v1.md) section 2 (ICU MessageFormat) and
section 8.1 (malformed message is a build error; missing plural category falls to `other`; never
crash), [`store-i18n-shims-v1.md`](../specs/store-i18n-shims-v1.md) section 4. Issues #195 and #1046.

## 1. Why an engine here

The catalog stored patterns but returned them verbatim, so `{count, plural, ...}` printed literally.
The spec fixes ICU MessageFormat as the source format. Full ICU needs the data pack, which is off in
the default build and CI ([`icu-data.md`](icu-data.md) section 4). The subset below needs no data, is
a pure function of (pattern, locale language, arguments) and is therefore deterministic everywhere.

## 2. Subset

| Form | Supported |
|---|---|
| `{name}` | string, int, double (integers print as digits, doubles shortest round-trip, no grouping) |
| `{n, number}`, `{n, number, style}` | locale grouping and separators, at most 3 fraction digits (section 8); styles `integer`, `percent` and ICU skeletons `::percent`, `::currency/EUR`, `::.00`, `::.0##`, `::precision-integer`, `::group-off`; any other style is rejected at parse time |
| `{t, date, style}`, `{t, time, style}` | `short`/`medium`/`long`/`full` (default `medium`); `t` is Unix seconds, rendered in UTC (section 8) |
| `{n, plural, =N{} zero{} one{} two{} few{} many{} other{}}`, `offset:N`, `#` | yes; `=N` beats a keyword, `#` prints n - offset |
| `{n, selectordinal, ...}` | yes; ordinal rules for `en` only, other languages are `other` |
| `{g, select, a{} other{}}` | yes; the argument must be a string |
| nesting | yes, depth <= 16, <= 1024 nodes, pattern <= 8 KiB |
| apostrophes | ICU default mode: `''` is `'`; `'` before `{`, `}` (and `#` in a plural) quotes up to the next lone `'` |
| `duration`, `{n, number, <pattern>}`, date skeletons, `spellout` ... | rejected (`UnknownArgumentType`) until the ICU pack lands |

`other` is required on every plural and select (parse error), so a missing category at run time always
has a branch. Errors are values (`MessageError`), never exceptions.

## 3. Plural rules

`plural_category(locale, value, ordinal)` is a code table of the CLDR cardinal rules (#1107): one = "i = 1
and v = 0" (en, de, nl, sv, fi, et, gl, ast, ur, sw, ...), one = "n = 1" (tr, hu, el, bg, nb, nn, no, af, sq,
eu, ka, kk, ...), one = "i = 0 or n = 1" (hi, bn, gu, kn, fa, zu, am, ...), and the languages with more
categories: es, ca, it, fr, pt (one and the `many` of whole millions), da, is, ru, uk, be, pl, hr, sr, bs,
cs, sk, sl, he, lt, lv, ro, ga, cy, mt and ar. Ordinals exist for en, fr, sv, it, hu, vi, ro, ms, fil, ga
and lo. A language outside the table, and the one-form languages (ja, zh, ko, vi, th, id), have only
`other` (ICU's root rule). Only the language subtag is read, so `en_US`, `en-GB` and `en` agree. A
non-integral value counts as `v != 0`; the fraction-digit operand `f` (hr/sr/bs fractions) and the
compact exponent `e` are not modelled, so those fractional forms select `other`. The table is code, not
the ICU data pack: `LocaleService::message` and `MessageCatalog::format` use it for every locale.

## 4. Catalog and service

- `MessageCatalog::create` parses every pattern; a malformed one is `I18nErrorCode::MalformedMessage`
  naming the id (the build-time rule). The parsed tree is stored per entry, so `format` never
  re-parses.
- `MessageCatalog::format(id, locale, args)` uses the same fallback chain as `text`, with plural rules
  of the *requested* locale. A missing id returns the visible key; a format error (missing argument,
  plural over a string) returns the visible id (the same contract as a missing key) and bumps `MessageDiagnostics::format_errors`.
  `text()` is unchanged.
- `LocaleService::format(id, args)` formats in the current locale; the result is a function of
  `epoch()`.

## 5. The IR expression

`message` (ir-v1-expr section 4): `{ "kind": "message", "id": "orders.count", "args": [{ "name":
"count", "value": Expr }] }`. The result is a string. It is additive and optional, so `irVersion`
stays 1 (a module without it is byte-identical).

- Validation: `id` non-empty, argument names unique identifiers, each value a valid expression
  (`TESSERA_IR_MALFORMED` otherwise). That the id exists in the catalog is a project-level check: the
  IR validator has no catalog, so the lowering of #1046 checks it (`TESSERA_SHIM_FORM`).
- Reads: a `message` reads whatever its argument values read, plus the locale epoch (a `t()` in a
  handler or an effect is the same kind inside an action, where there is no render to repaint, #1106). The read
  collector treats it as the union of its arguments; the locale-epoch dependency is carried by the
  expression kind itself (a render that contains a `message` re-evaluates on `LocaleService::changed()`).
- Evaluator: the pure IR evaluator evaluates the arguments and asks the installed resolver
  (`Evaluator::set_message_resolver`, the default-locale catalog of the preview) for the text; with no
  resolver, or an id it does not know, the value is the visible id, as the runtime shows a missing key.
  It no longer rejects the kind (#1105).
- Codegen: `emit_message.cpp` emits `LocaleService::message(<cached service pointer>, id, {{name, value}...})`, one full-expression so the argument views outlive the call. The component must bind `LocaleService` (the i18n shim writes the binding); a render read also reads its `epoch_changed` observable and the read collector adds that observable's bit to every binding that contains a `message`, so a locale change repaints it once. A `message` inside a handler or an effect needs only the service. Without the binding codegen reports `TESSERA_CODEGEN_UNSUPPORTED`.

## 6. Alternatives rejected

Linking ICU's `MessageFormat` now: pulls the data pack and a C++ API that allocates freely, against the
default build. A `{{name}}` i18next interpolation engine: the shim maps `{{name}}` to ICU `{name}`
at conversion time (shim design), so one engine suffices.

## 8. Number and date/time data without an ICU pack (#1084)

The styles read small CLDR-subset tables compiled in (`message_format_number.cpp`, `message_format_datetime.cpp`), so they are deterministic and need no data pack. Numbers: separators, minimum grouping digits (es and pl group from five digits), Indian 3;2 grouping (hi, `-IN`), percent gap (de/es `U+00A0`, fr `U+202F`, tr prefix) and currency layout (prefix, spaced prefix, suffix) for about 25 languages; an unknown language uses root (en) separators. Currencies carry a symbol and fraction digits (JPY/KRW/VND/CLP are 0); an unknown code prints as the code. Rounding is half-even on the binary value (ICU rounds the decimal; the two differ only on inexact halves). Dates: month/weekday names and the four CLDR patterns for en, de, fr and es; any other language gets the CLDR root numeric patterns (`y-MM-dd`, `HH:mm`). en times use `U+202F` before AM/PM (CLDR 42+). The time zone is always UTC, long and full time append `UTC`.

Second slice (#1154): DecimalFormat patterns (`{n, number, #,##0.00}`, `000.#`, `#,##0.0%`, quoted literal prefix and suffix; grouping sizes and symbols follow the locale, a comma only switches grouping on; negative subpatterns, `¤` and exponent patterns are rejected), `::compact-short` / `::compact-long` (`message_format_compact.cpp`: two significant digits below 100 of the scale, carry into the next scale, en/fr/es/de plus CLDR root `K M G T`; de does not abbreviate thousands; long names are en only and other languages fall back to short), `::scientific` (`1.235E5`, fraction digits per the style), regional number overrides (de-CH `U+2019` and `.`, de-AT, pt-PT minimum grouping 2 and suffix currency, es-MX) and date tables for it, pt, nl, ja and zh (ja/zh print numeric dates with weekday names).

Third slice (#1172): date tables for ru, pl, tr and ko (`message_format_datetime.cpp`; ru and pl use the genitive month names a date takes, ru adds the `г.` suffix, tr puts the weekday last in `full`, ko writes numeric dates and puts the day period first: `오전`/`오후` before `h:mm`). The engine alone is the leaf library `tessera_message_format` (no service contract, no text stack), so the designer preview and its Wasm modules link it without `tessera_appfw_core` (#1120).

Not covered, tracked in #1172 follow-ups: unit styles, date skeletons and field widths beyond the four styles, non-Gregorian calendars, local time zones, currency display names, per-locale currency symbols beyond the table, non-Latin digits, compact long names beyond en, and date locales beyond en, de, fr, es, it, pt, nl, ja, zh, ru, pl, tr and ko (sv, da, nb, fi, cs, uk, ar, hi, th, vi, id, ...).

## 7. Tests

`tests/unit/appfw_i18n_data_tests.cpp` covers section 8; `tests/unit/appfw_i18n_format_tests.cpp` (in `appfw_i18n`): arguments, plural/ordinal/select, offset,
exact-over-keyword, nesting, apostrophes, every parse error code, format errors, per-language
categories, catalog and service wiring. IR: `test_message_read_validation` in `tests/unit/ir_construct_tests.cpp` and `test_message_expression` in `tests/unit/ir_json_tests.cpp`; the evaluator's key fallback and resolver in `tests/unit/ir_eval_tests.cpp`. The codegen refusal is a single `fail` in `emit_expr` and has no unit seam of its own (no existing test drives `emit_expr` for the sibling kinds either).
