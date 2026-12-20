# Interpreter standard library v1 (ADR-140 section 3.3, issue #1798)

Status: normative for the interpreted tier's standard-library calls. It describes the canonical
IR `call` names the front end emits, how the evaluator answers them, and the host seams that keep
every result deterministic. The compiled tier keeps its existing subset rules and diagnostics; a
form this document adds is interpreted tier only.

## 1. IR surface and tier rule

Every standard-library operation is one IR `call` expression (`ir-v1-expr.md` section 4.2) whose
`callee` is the canonical name in the tables below. The validator allowlist includes every name
(`validate_expr.cpp`), so an interpreted module validates unchanged; generated C++ codegen never
emits these names because compiled lowering rejects the source form first.

A unit that uses any canonical name records `stdlib` in the module's additive sorted unique
`dynamicFeatures` list (`ir-v1.md` section 1). Existing common calls (`length`, `min`, `max`,
`slice`, `trim`, `toUpperCase`, `toLowerCase`, `toFixed`, `startsWith`, `endsWith`, `includes`,
`mapOf`/`mapGet`/`mapHas`/`mapSet`/`mapDelete`/`mapKeys`/`mapValues`, `isArray`) keep their
existing `dynamicFeatures` identifiers; `stdlib` is only for the new set (`is_stdlib_call_name`
in `stdlib_lowering.cpp`).

In the compiled tier the new source forms keep their prior diagnostics: `.join`, `.push`, `at`,
`concat`, `flat`, `flatMap`, `find`, `some`, `every`, `indexOf` are
`TESSERA_JSX_SUBSET_ARRAY_METHOD`; `new Date`/`new Intl...` are `TESSERA_JSX_SUBSET_CLASS`; a
non-map object literal, a dynamic member read and `?.` forms are `TESSERA_IR_UNSUPPORTED` or the
existing subset code. The interpreted tier accepts the forms listed in this document and records
`stdlib`.

## 2. Host seams and determinism

The evaluator never reads the wall clock, the OS locale or unseeded randomness.

| Seam | API | Default when unset |
|---|---|---|
| Clock | `Evaluator::set_clock(const runtime::Clock*)` | epoch 0 (`Date.now()` is `0`) |
| Locale tag | `Evaluator::set_locale(std::string)` (default `"en_US"`), `locale()` | `"en_US"` |
| Locale callbacks | `Evaluator::set_locale_callbacks(const LocaleCallbacks&)` (`stdlib.hpp`): `format_number`, `format_date_time` | deterministic locale-independent fallback |
| Random source | `Evaluator::set_random_source(source, context)` returning a value in `[0, 1)` | SplitMix64 stream seeded by 0 |
| Random seed | `Evaluator::set_random_seed(std::uint64_t)` | seed 0 |

A host random source returning NaN or a value outside `[0, 1)` is refused as
`TESSERA_IR_EVAL_TYPE`. `Date` over `ManualClock` and a fixed seed reproduce every result on
every machine.

## 3. Budget contract

Every `call` charges one step in `Evaluator::eval_call` before dispatch. Pure standard-library
calls report additional steps (element visits for array/string/object operations and JSON
tokens/nodes) which `eval_stdlib_call` charges with `charge_steps`. A callback-taking array
method invokes its callback through `Evaluator::apply_function`, so each element or comparison
charges its own step and the callback body is budgeted as ordinary IR. `arraySlice`, `arrayFrom`
and `arraySort` charge their result length in addition to callback steps.

Large results are refused before allocation where the operation can predict the size
(`stringRepeat`, `stringPadStart`/`stringPadEnd`, `arrayJoin`, `objectOf`, `objectMerge`,
`objectFromEntries`, JSON parse/stringify); every call result is also passed through
`check_value_budget` (`TESSERA_IR_EVAL_BUDGET`). A template literal charges one step per part and
checks the accumulated text against `max_value_bytes` before it grows, so a long template stops at
the budget instead of allocating first. Exceeding `max_steps`, `max_value_bytes` or `max_depth`
uses the existing budget errors and leaves no partial stored value.

## 4. Value model additions

- `DateValue { double epoch_ms }`: an instant on the injected clock, valid when finite and within
  +/-8.64e15 ms; UTC only, no host timezone.
- JSON trees remain `JsonValue` (null, bool, number, string, array, object). Primitive JSON values
  compare equal to their plain `Value` counterpart (`values_equal`); arrays/objects compare
  structurally.
- Plain objects are `JsonValue` objects (`objectOf`/`objectMerge`/`objectFromEntries`), insertion
  ordered; a duplicate key keeps its first position and its last value.
- `arrayJoin`, `includes`, `length` and `String` accept `Value` lists, tuples and JSON arrays;
  string operations count UTF-8 code points for lengths and indexes while substring ranges and
  searches use decoded text.

## 5. Array calls

All operations are pure: the receiver is never mutated; `push`, `sort`, `toReversed`, `toSorted`,
`toSpliced` and `with` return a new list. Out-of-range reads return null; `arrayWith` out of range
is `TESSERA_IR_EVAL_RANGE`.

| Call | Source | Semantics |
|---|---|---|
| `arrayJoin(recv[, sep])` | `a.join(s)` | Separator defaults to `","`; null/JSON-null items join as empty text |
| `valueAt(recv, i)` | `a.at(i)`, `s.at(i)` | Negative index counts from the end; out of range is null |
| `valueIndexOf(recv, x[, from])`, `valueLastIndexOf` | `a.indexOf(x[, i])`, `s.indexOf(x)` | First/last equal element (`values_equal`) or code-unit offset as int, `-1` when absent |
| `valueConcat(recv, ...xs)` | `a.concat(...)`, `s.concat(...)` | Lists append list items and scalars; strings append `String(x)` |
| `arrayFlat(recv[, depth])` | `a.flat(depth)` | Flatten nested list/JSON-array levels, depth clamped 0..64 (default 1) |
| `arrayReversed(recv)` | `a.toReversed()` | New list in reverse order |
| `arrayToSpliced(recv, start[, delete[, ...items]])` | `a.toSpliced(...)` | Copy with start clamped (negative from end) and delete count clamped |
| `arrayWith(recv, i, value)` | `a.with(i, v)` | Copy replacing index `i` (negative from end); out of range is a range error |
| `arrayPush(recv, ...items)` | `a.push(...items)` | New list appending items; the receiver is unchanged |
| `arraySlice(recv[, start[, end]])` | `a.slice(...)`, `s.slice(...)` | New list or code-point substring; negative bounds count from the end; clamped |
| `arrayMap(recv, fn)`, `arrayFilter(recv, fn)` | `a.map(fn)`, `a.filter(fn)` | Callback receives `(item, index)`; `filter` requires a bool result |
| `arrayFind(recv, fn)`, `arrayFindIndex(recv, fn)` | `a.find(fn)`, `a.findIndex(fn)` | First matching item (null if none) or index (`-1` if none) |
| `arrayFindLast(recv, fn)`, `arrayFindLastIndex(recv, fn)` | `a.findLast(fn)`, `a.findLastIndex(fn)` | Same from the end |
| `arraySome(recv, fn)`, `arrayEvery(recv, fn)` | `a.some(fn)`, `a.every(fn)` | Bool; short-circuits |
| `arrayForEach(recv, fn)` | `a.forEach(fn)` | Invokes the callback for each element; returns null |
| `arrayReduce(recv, fn[, initial])`, `arrayReduceRight` | `a.reduce(fn, init?)` | Callback receives `(accumulator, item, index)`; without an initial value an empty list is `TESSERA_IR_EVAL_TYPE` |
| `arrayFlatMap(recv, fn)` | `a.flatMap(fn)` | Maps each element and flattens one array level |
| `arraySort(recv[, comparator])` | `a.sort(fn?)`, `a.toSorted(fn?)` | Stable copy sort; the comparator returns a number (`< 0`, `0`, `> 0`); the default order is `compare_order` (numbers, strings, bools; mixed kinds are `TESSERA_IR_EVAL_TYPE`) |
| `arrayFrom(source[, mapFn])` | `Array.from(x, fn?)` | List/JSON array copy, or a string split by code point; optional map callback |
| `arrayOf` is not an IR call (`Array.of(...)` lowers to an array literal) | `Array.of(...)` | Array literal value |

## 6. String and Number calls

| Call | Source | Semantics |
|---|---|---|
| `stringFrom(x)` | `String(x)` | `String` conversion; template text follows the IR template rule with JSON primitives, Date and container text added for the interpreted tier |
| `stringCharAt(s, i)` | `s.charAt(i)` | Code point at `i` or empty string |
| `stringCharCodeAt(s, i)` | `s.charCodeAt(i)`, `s.codePointAt(i)` | Unicode code point as int, or float NaN out of range |
| `stringFromCharCode(...codes)` | `String.fromCharCode(...)` | UTF-8 text of code points (masked to Unicode range) |
| `stringPadStart(s, n[, pad])`, `stringPadEnd` | `s.padStart(n, p)` | Pad by code points with `pad` (default space); never shortens |
| `stringRepeat(s, n)` | `s.repeat(n)` | `n` copies; negative is `TESSERA_IR_EVAL_RANGE`; checks value bytes before building |
| `stringSubstring(s[, start[, end]])` | `s.substring(a, b)` | Code-point slice; bounds clamp and swap when reversed |
| `stringTrimStart(s)`, `stringTrimEnd(s)` | `s.trimStart()`, `s.trimEnd()` | ASCII whitespace |
| `stringSplit(s[, sep[, limit]])` | `s.split(...)` | Literal separator; an omitted/null separator yields the whole string, an empty one splits by code point; `limit` bounds parts |
| `stringReplace(s, search, replacement)`, `stringReplaceAll` | `s.replace(a, b)`, `s.replaceAll(a, b)` | Literal first/all replacement; empty search follows JavaScript's insertion rule |
| `compare(a, b)` | `a.localeCompare(b)` | Locale-independent total order: `-1`, `0`, `1` |
| `numberFrom(x)` | `Number(x)` | Numbers pass through; bool/null/Date become 0/1/epoch ms; strings trim and parse decimal, `0x` hex, `Infinity`; JSON primitives convert; anything else NaN |
| `numberParseInt(s[, radix])` | `parseInt(s, radix)`, `Number.parseInt` | Leading scan; `0x` hex for radix 0/16; `0` radix defaults to 10 |
| `numberParseFloat(s)` | `parseFloat(s)` | Leading decimal scan; `".5"` accepted |
| `numberToString(x[, radix])` | `x.toString(radix)` | Base 10 for all numbers; radix 2..36 only for int; other radix for float is `TESSERA_IR_EVAL_UNSUPPORTED` |

`Number.isFinite`, `Number.isNaN`, `Number.isInteger` and `Number.isSafeInteger` return bool and
only accept number operands as true (0 args or a wrong type are arity/type errors). The constants
`numberMaxSafeInteger`, `numberMinSafeInteger`, `numberEpsilon`, `numberMaxValue`,
`numberMinValue`, `numberPositiveInfinity`, `numberNegativeInfinity` and `numberNaN` are
zero-argument calls.

## 7. Math calls

`mathMax(...)`, `mathMin(...)` accept any number of numbers (empty is -Infinity/+Infinity; any NaN
yields NaN; all-int arguments return int, a mixed or float set returns float); `abs`, `floor`,
`ceil` and `round` reuse the existing pure calls. `mathPow`, `mathAtan2` and `mathImul` take two
arguments; the rest take one: `mathSqrt`, `mathCbrt`, `mathExp`, `mathExpm1`, `mathLog`,
`mathLog1p`, `mathLog2`, `mathLog10`, `mathSin`, `mathCos`, `mathTan`, `mathAsin`, `mathAcos`,
`mathAtan`, `mathSinh`, `mathCosh`, `mathTanh`, `mathAsinh`, `mathAcosh`, `mathAtanh`,
`mathTrunc`, `mathSign`, `mathFround` (binary32 rounding), `mathClz32`. `mathHypot(...)` accepts
any number of numbers. Zero-argument constants: `mathPi`, `mathE`, `mathLn2`, `mathLn10`,
`mathLog2e`, `mathLog10e`, `mathSqrt1_2`, `mathSqrt2`. `mathRandom()` draws from the host seam
above.

## 8. Object calls

| Call | Source | Semantics |
|---|---|---|
| `objectOf(k1, v1, ...)` | `{ a: 1, ... }` | Alternating key/value pairs into a JSON object; keys convert with `String`; a repeated key keeps its position and last value |
| `objectMerge(o1, ...)` | `{ ...base, ... }`, object spread | Copies members of records, maps and JSON objects (null is empty); later keys overwrite earlier, keeping first position. An interpreted-tier object literal may spread any number of times at any position: each written run between spreads lowers to one `objectOf` and the parts merge in source order |
| `objectEntries(o)` | `Object.entries(o)` | List of `[key, value]` pairs in insertion order |
| `objectFromEntries(pairs)` | `Object.fromEntries(pairs)` | List/tuple/JSON array of two-element pairs into a JSON object |
| `mapKeys(o)`, `mapValues(o)` | `Object.keys(o)`, `Object.values(o)` | Existing calls extended to records, JSON objects and JSON arrays (decimal string keys) |

A computed key in a source object literal becomes a string through `String` at run time. A
dynamic member read (`obj.field` whose base is not a dotted IR ref, a call result or a local
initializer) lowers to `indexGet(base, "field")`: null base and missing member yield null, records,
maps and JSON objects yield the member. `list[i]` on an unknown receiver lowers the same total
read; `?.` uses `OptionalField` (which the evaluator answers for records, JSON objects and maps,
with array/string `length`) and `a?.[k]` lowers to `indexGet`.

## 9. JSON calls

`jsonParse(text)` parses strict RFC 8259 into a JSON value: null, bool, number (binary64; overflow
is +/-Infinity, underflow 0), string with `\" \\ \/ \b \f \n \r \t \uXXXX` and surrogate pairs,
array and object. Nesting is capped at 128 levels (`TESSERA_IR_EVAL_JSON`); malformed text and
trailing bytes are `TESSERA_IR_EVAL_JSON`; every value and token charges a step; string/node bytes
are checked against `max_value_bytes` while parsing. Duplicate object keys keep the first
position and the last value.

`jsonStringify(value[, replacer[, space]])` writes compact JSON by default; a number argument to
`space` gives that many spaces (clamped 0..10, default 3 empty) and a string gives its first 10
bytes as the indent unit, so `JSON.stringify(v, null, 2)` is pretty-printed. NaN and +/-Infinity
write as `null`; strings escape quotes, backslashes and control characters; records, maps and
`Date` (ISO text, null for an invalid date) are serialized; functions, elements and cast failures
are omitted as object properties and become `null` in arrays, and a non-serializable top-level
value is `TESSERA_IR_EVAL_TYPE`. Nesting is capped at 128 levels.

`String(array)` joins elements with `,` (null/JSON-null as empty), and `String(object)` is its
compact JSON text.

## 10. Date calls

A `Date` value is `DateValue{epoch_ms}` in UTC; there is no host timezone and no timezone
database. Dates outside +/-8.64e15 ms are invalid (`NaN` time value): getters return NaN,
`dateToISOString` is `TESSERA_IR_EVAL_RANGE`, `dateToJSON` is null.

| Call | Source | Semantics |
|---|---|---|
| `dateNow()` | `Date.now()` | Current epoch milliseconds from the injected clock |
| `dateFromMillis([x])` | `new Date()`, `new Date(ms)`, `new Date(text)`, `new Date(date)` | Clock when no argument; number/Date copy or ISO string parse; invalid date is NaN |
| `dateFromString(text)` | `new Date(text)` | ISO-8601 parse; invalid is an invalid `Date` |
| `dateFromFields(y, month[, d[, h[, min[, s[, ms]]]]])` | `new Date(y, month, ...)` | Zero-based month; defaults day 1 and time 0; overflow fields normalize; years 0..99 are 1900..1999 |
| `dateUtc(y, month[, ...])` | `Date.UTC(...)` | Same field rules, returns epoch milliseconds as float |
| `dateParse(text)` | `Date.parse(text)` | ISO-8601 parse; returns epoch milliseconds or NaN |
| `dateGetTime(d)` | `d.getTime()` | Epoch milliseconds (clipped/truncated to integer ms) or NaN |
| `dateGetUTCFullYear`, `...Month`, `...Date`, `...Day`, `...Hours`, `...Minutes`, `...Seconds`, `...Milliseconds` | corresponding `getUTC*()` methods | UTC calendar fields (month 0..11, weekday 0 Sunday..6 Saturday); NaN for invalid |
| `dateGetTimezoneOffset(d)` | `d.getTimezoneOffset()` | `0` (UTC only) or NaN |
| `dateToISOString(d)` | `d.toISOString()` | `YYYY-MM-DDTHH:mm:ss.sssZ`; expanded `+/-YYYYYY` outside 0000..9999; error on invalid |
| `dateToJSON(d)` | `d.toJSON()` | ISO text or null on invalid/null |

ISO input accepts `YYYY-MM-DD`, optional `THH:mm[:ss[.sss]]`, and `Z` or `+/-HH[:mm]` offsets; a
date-time without a zone is UTC (deterministic; JavaScript's local-time rule is not used).
`Date` values are immutable: mutating setters are not part of v1.

## 11. Intl calls

The source forms lower to two calls; the host locale service's number/date formatters are the
callbacks of section 2:

| Call | Source | Arguments |
|---|---|---|
| `intlFormatNumber(value[, locale[, options]])` | `new Intl.NumberFormat(locale?, options?).format(value)` | `value` number; `locale` string or null (default `Evaluator::locale()`); `options` object with `style` (`decimal`, `percent`, `currency`), `currency` (ISO code required for currency), `minimumFractionDigits`/`maximumFractionDigits` (integer 0..20, min <= max), `useGrouping` (bool) |
| `intlFormatDate(value[, locale[, options]])` | `new Intl.DateTimeFormat(locale?, options?).format(value)` | `value` Date or epoch milliseconds; `locale`; `options` with `dateStyle`/`timeStyle` (`short`, `medium`, `long`, `full`), `time` (bool extension), `timeZone` (only `UTC`/`Etc/UTC`; others are `TESSERA_IR_EVAL_UNSUPPORTED`) |

With `LocaleCallbacks::format_number` installed, the callback receives the resolved value, the
locale tag and parsed `NumberFormatOptions`; its returned string is the result. Otherwise the
deterministic fallback formats the value with `fixed_text` (decimal default up to 3 fraction
digits, percent default 0 and value times 100, currency default 2), strips trailing zeros down to
the minimum, groups the integer part with `,` when `useGrouping` is not false, and appends `%` or
prefixes `<CURRENCY> `. `format_date_time` receives `(unix_seconds, locale,
DateTimeFormatOptions)` and may return `std::nullopt` to fall back. The fallback date styles are:
short `M/D/YYYY`; medium `Mon D, YYYY`; long `Month D, YYYY`; full `Weekday, Month D, YYYY`, with
an appended time `HH:MM` (short/medium `timeStyle`) or `HH:MM:SS` (long/full). Invalid dates and
options are `TESSERA_IR_EVAL_RANGE`.

## 12. Tests

- `tests/unit/interpreter_stdlib_eval_tests.cpp`: table cases per built-in (Array, String,
  Number, Math, JSON, Object), callback methods, error codes.
- `tests/unit/interpreter_stdlib_host_tests.cpp`: `ManualClock` Date, locale callbacks and
  fallback, fixed-seed/source random, and budget tests for large inputs (a huge array `join` and
  `sort`, a deeply nested and a long JSON token stream, and a long template).
- `tests/unit/interpreter_stdlib_tsx_tests.cpp`: end-to-end interpreted TSX samples (`join`,
  `Math.max`, object literals including multiple and interior spreads, JSON, component and
  arrow/function parameter destructuring including array patterns in inline handlers, optional
  chaining, template literals, Date, Intl) plus the pinned compiled-tier rejections.
