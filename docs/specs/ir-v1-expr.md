# Tessera IR v1: expressions, validation and versioning

Status: proposed. Second part of the normative [Tessera IR v1](ir-v1.md) (split to respect the
600-line document limit, the same way [`jsx-subset-v1.md`](jsx-subset-v1.md) is split). Sections
1-3 (top level, the component model, handlers, node kinds and the record type table) are in part 1;
section numbers continue from there, so every `section N` reference in the specs and ADRs stays
valid.

## 4. Expressions

V1 expressions are pure and statically analyzable:

| Kind | Shape | Notes |
|---|---|---|
| `literal` | `{ "kind": "literal", "value": 42 }` | bool/int/float/string/null |
| `ref` | `{ "kind": "ref", "id": "state::count" }` | prop/state/ref/animated/environment/local. `present` (optional, also on `recordUpdate` for its `base`) is a bit mask: bit `i` set means the first `i + 1` dotted segments of the id name a nullable value a guard proves present ([nullable values](jsx-subset-v1-nullable.md)) |
| `binary` | `{ "kind": "binary", "op": "+", "left": Expr, "right": Expr }` | `+ - * / % == != < <= > >= && \|\|`; `+` concatenates when either operand is a string (section 4.1) |
| `unary` | `{ "kind": "unary", "op": "!", "value": Expr }` | `! - +`; `typeof` (ADR-140 interpreted tier) yields `"string"`, `"number"`, `"boolean"` or `"object"` |
| `conditional` | `{ "kind": "conditional", "test": Expr, "then": Expr, "else": Expr }` | no side effects |
| `template` | `{ "kind": "template", "parts": [string|Expr] }` | string interpolation |
| `call` | `{ "kind": "call", "callee": "formatNumber", "args": [Expr] }` | allowlisted pure functions only (section 4.2) |
| `array` | `{ "kind": "array", "items": [Expr] }` | list literal: a state/prop initial, or a list of literals of one type (a module constant) read in an expression or as a loop source. Lowering accepts literal elements only, per jsx-subset-v1 section 8.4 |
| `record` | `{ "kind": "record", "type": "Size", "fields": [{ "name": "w", "value": Expr }] }` | record value (section 4.3, ADR-051); a value position only |
| `optionalField` | `{ "kind": "optionalField", "field": "name", "value": Expr }` | `a?.b` over an `optional<T>` (ADR-066 item 1); the result is an `optional<T>` of the field's type |
| `coalesce` | `{ "kind": "coalesce", "value": Expr, "fallback": Expr }` | `a ?? b` over an `optional<T>` (ADR-066 item 1); the result is the optional's inner type |
| `listFilter` | `{ "kind": "listFilter", "item": "row", "list": Expr, "predicate": Expr }` | `list.filter(item => <bool>)` (ADR-066 item 3); the result is a list of the same element type |
| `listSlice` | `{ "kind": "listSlice", "list": Expr, "bounds": [Expr] }` | `list.slice(start[, end])` (ADR-066 item 3); both bounds are clamped to the list |
| `listSort` | `{ "kind": "listSort", "mode": "key", "item": "row", "list": Expr, "value": Expr }` | `list.sort()` (`mode` `default`, no `value`), `list.sortBy(item => <key>)` (`mode` `key`) or `list.sort((a, b) => <bool>)` (`mode` `less`, `item` and `other` are the two bindings, ADR-132); the result is a stably sorted list of the same element type and the source is never mutated. `value` is the key or the strict-less predicate |
| `listIndex` | `{ "kind": "listIndex", "list": Expr, "index": Expr, "field": "label", "fallback": Expr }` | `list[i]` (ADR-134): the element at the `int` index, then the optional dotted member path `field`; an index outside the list reads `fallback`, the zero value of the result type unless the source wrote `list[i] ?? d`. Total, never an error |
| `listConcat` | `{ "kind": "listConcat", "parts": [Expr] }` | `[...a, x, ...b]` (ADR-111 item 3): every part is a list, an element is a one-element `array`; the result is the concatenation in source order |
| `listMap` | `{ "kind": "listMap", "item": "row", "index": "i", "list": Expr, "value": Expr }` | `list.map(item => <value>)` in a value position (issue #1533); `index` is written only when the arrow names one, and the result is a list whose element type is `value`'s type. A JSX-returning `.map` is the render loop, not this kind |
| `listReduce` | `{ "kind": "listReduce", "acc": "sum", "item": "row", "list": Expr, "initial": Expr, "value": Expr }` | `list.reduce((acc, item) => <value>, init)` (issue #1533): a left fold whose result is `value`'s type; an empty list yields `initial`. The initial argument is required (no JS no-init overload), and there is no index binding (the IR carries two binding fields, so a three-parameter arrow is rejected at lowering) |
| `message` | `{ "kind": "message", "id": "orders.count", "args": [{ "name": "count", "value": Expr }] }` | catalog message read (issue #1046, [`message-format.md`](../design/message-format.md)); the result is a string that depends on the locale epoch. `id` is non-empty, argument names are distinct one-word names, values are expressions. Additive and optional, `irVersion` stays `1`. The pure evaluator formats it through an installed resolver and otherwise yields the visible id; codegen emits a `LocaleService::message` read when the component binds the locale service and its epoch observable (the i18n shim does) |
| `recordUpdate` | `{ "kind": "recordUpdate", "type": "Size", "base": "state::size", "fields": [{ "name": "w", "value": Expr }] }` | `{ ...record, field: value }` (ADR-066 item 3, ADR-051); an omitted member keeps the base's value |
| `handlerRef` | `{ "kind": "handlerRef", "id": "handler::1", "type": "handler<string>" }` | a declared handler carried by a static-context provider (issue #1612); resolved at compile time to a provider thunk, never a run-time function value. Valid only as a provider value or a handler-typed record member |
| `typeGuard` | `{ "kind": "typeGuard", "param": "v", "value": Expr, "predicate": Expr }` | ADR-140 section 2 (#1796): a user type guard call; `param` is bound in the predicate's own scope, the predicate is a `bool` expression and the result is a `bool`. Interpreted tier only, additive and omitted when unused |
| `checkCast` | `{ "kind": "checkCast", "type": "Box", "value": Expr }` | ADR-140 section 2 (#1796): a checked cast; `type` is an IR type (`unknown`, `tuple<T1,...>`, `list<T>`, `optional<T>`, `map<string,V>` or a declared record). The result is the converted value or a `CastFailure` value, never an exception or undefined behavior. Interpreted tier only, additive and omitted when unused |
| `lambda` | `{ "kind": "lambda", "name": "f", "params": ["x"], "body": Expr }` | ADR-140 section 3.1 (#1797): a function value; optional `name` binds the function inside its own body for recursion, and the evaluator captures the creating scope by value (render capture semantics). Interpreted tier only, additive |
| `invoke` | `{ "kind": "invoke", "callee": Expr, "args": [Expr] }` | ADR-140 section 3.1 (#1797): call a function value; the callee must evaluate to a function and the argument count must equal `params`. Interpreted tier only, additive |
| `componentRef` | `{ "kind": "componentRef", "id": "comp::Card" }` | ADR-140 section 3.2 (#1797): a declared component used as a value. Interpreted tier only, additive |
| `element` | `{ "kind": "element", "element": Node }` | ADR-140 sections 3.1 and 3.2 (#1797): a JSX element or fragment as a value; `element` is the node template (section 3 of ir-v1.md), and the evaluator captures the creating scope so the template builds in that render. Interpreted tier only, additive |

Rejected: member access on arbitrary objects, indexing anything but a list (`listIndex`) or a map (`mapGet`), assignments,
`await`, `yield`, `new`, dynamic imports, and any call with side effects. Function expressions are the `lambda` form in
the interpreted tier and are rejected in the compiled tier.

**`optionalField` and `coalesce` (additive, ADR-066 item 1).** Both are optional in the format: a
module that writes neither is byte-identical to the IR before them, so `irVersion` stays `1`
(section 12). `optionalField` takes one operand (the optional base) and a `field` name; an absent
base yields an absent result, so a chain short-circuits. `coalesce` takes two operands and evaluates
the fallback only when the value is absent, exactly as a `conditional` evaluates one branch. The
evaluator and the generated C++ implement the same rule: the evaluator's `null` and C++'s empty
`std::optional` are the absent value. In a text position `coalesce` is typed as its fallback and
`optionalField` as the (unwrapped) field; a bare `optionalField` prints the zero value when absent.

**`listFilter`, `listSlice`, `listSort`, `listIndex`, `listMap`, `listReduce` and `recordUpdate`
(additive).** All of them are optional in
the format, so a module that writes none is byte-identical to the IR before them and
`irVersion` stays `1`. `listFilter` binds `item` in the predicate's own scope, so the predicate cannot
see or write the enclosing one; the predicate is one expression, not a body. `listSlice` clamps both
bounds to the list, as JavaScript does, so an out-of-range bound is not an error. `listSort`
(ADR-132) binds `item` (and, in `less` mode, `other`) in the value's own scope; it is stable, returns
a new list and never mutates the source. `listIndex` (ADR-134) always carries its `fallback`, so
an out-of-range index is not an error and needs no type table: the evaluator evaluates the fallback
(only then), and generated C++ reads a zero fallback through `list_at`, a reference to the element
or to one static zero per element type. The fallback is a record-value position (a record element's
zero value is a record); a declared list must be a value list and `field` must name its members
(section 9). `listMap` and `listReduce` (issue #1533) are the value forms of the array methods that
already exist in render position: `listMap` binds `item` (and `index`, an `int`, when the arrow
names one) in its element expression's scope, and its result element type is that expression's
type; `listReduce` binds `acc` and `item` in the fold expression's scope, evaluates `initial` in
the outer scope, and yields the fold's type, or `initial` for an empty list. Both are pure
single-expression arrows, exactly like a filter predicate; one element evaluation is one
evaluator budget step, so a budget spent mid-fold refuses the whole value and no setter stores it.
`recordUpdate`
names its base by ref id and writes only the members it changes, so the result keeps the record's
member order and an omitted member keeps the base's value. `listFindIndex` (issue #1884) is the
value form of `.findIndex`: operands are the list and a boolean predicate, `item` and optional
`index` bind the predicate's names, and the result is the zero-based index or `-1`. The evaluator and the generated C++
(`tessera/ui/scene/list_ops.hpp`) share one definition of each rule.

**`handlerRef` (additive).** A static context whose value is a handler (`handler` or
`handler<T1,...>`) or a record with handler members carries a `handlerRef` naming a declared handler
or binding of the providing component. The validator checks the handler's signature against the
context type; generated code passes a provider pointer and a static thunk into the generated base
(no `std::function`) and calls it through a `callContext` action. `irVersion` stays `1`; a module
without a handler context is byte-identical.

### 4.1 Numeric semantics

These rules apply identically in the IR evaluator (Wasm designer) and in generated C++; a differential test checks this ([`designer.md`](../design/designer.md) section 9). They were decided by the project owner.

| Topic | Rule |
|---|---|
| `int` | Signed 32-bit two's complement |
| `float` / `double` | `double` is IEEE-754 binary64 (C++ `double`), and so is every expression result. `float` is a 32 bit C++ `float` cell: a store (initial, `set`) rounds to binary32 (nearest even), arithmetic stays binary64 |
| Integer overflow in `+ - *` and unary `-` | Wraps modulo 2^32 (generated C++ computes in `uint32_t` and converts to `int32_t`, so there is no undefined behavior). `-` of the minimum `int` gives the minimum `int` |
| `/` | On two `int` operands: C++ integer division, truncating toward zero; `x / 0` gives `0` with `TESSERA_IR_INT_MODULO_ZERO`, the minimum `int` `/ -1` wraps to the minimum, and a literal zero divisor is a codegen error (#1887). Any `float` operand: float division (IEEE-754: `Infinity`, `-Infinity`, `NaN`) |
| `%` on two `int` | Result has the sign of the left operand (as in C++ and JavaScript). `x % 0` gives `0` and reports the runtime diagnostic `TESSERA_IR_INT_MODULO_ZERO` once per expression node per session; the minimum `int` `% -1` gives `0`. `%` with a `float` operand is `fmod` in the evaluator, with IEEE-754 results for zero divisors; generated C++ rejects it (#1887: no `%` on `float`/`double`), and rejects a literal zero divisor. Generated code does not emit the zero-divisor diagnostic yet |
| Mixed `int` and `float` operands | The `int` converts to `float` exactly |
| `+` with a string operand | Concatenation, and the result is a `string`; the other side is concatenated as text. A number on the other side is formatted exactly as a template substitution formats it, so `"#" + n` and `` `#${n}` `` produce the same text — chains nest left-associatively and each side formats independently (issue #1745). Every other binary operator stays numeric and rejects a string operand |
| Comparison and `==`/`!=` on `float` | IEEE-754: any comparison with `NaN` is false except `!=`, which is true |
| `float` to `int` | Never implicit. The function `toInt` truncates toward zero; `NaN` gives `0`; values outside the `int` range saturate to the minimum or maximum `int` |
| Number to string (template, text child) | `int`: base 10 with a leading `-` for negatives. `float`: the shortest decimal text that parses back to the same value (the output of C++ `std::to_chars` without a precision), `NaN`, `Infinity` or `-Infinity`; negative zero prints as `-0`. No locale is ever consulted |

### 4.2 Pure functions

A `call` expression may name only the functions in this table. They are pure, total (never throw), locale-independent, and are named without a namespace. In source they are imported by name from `"tessera"` ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 4). `Math.max`/`Math.min` map to `max`/`min`, or to `maxOf`/`minOf` for one spread argument (`Math.max(...list)`, issue #1884); `Math.abs`, `Math.floor` and `Math.ceil` map to `abs`, `floor` and `ceil`, and `Math.round(x)` to `floor(x + 0.5)`, so a half rounds toward +infinity as in JavaScript (the bare `round` rounds it away from zero). `Math.floor`, `Math.ceil` and `Math.round` give an `int` (they lower inside `toInt`). Other `Math.*` calls are not available in pure source (a Stage frame expression adds its frame functions). A project's own [pure helper](pure-helpers-v1.md) is inlined before lowering and is never a `call`.

| Function | Signature | Result |
|---|---|---|
| `min(a, b)`, `max(a, b)` | `(int, int) -> int`; otherwise `(float, float) -> float` | Smaller / larger value. With `NaN`, the result is the other operand; both `NaN` gives `NaN` |
| `maxOf(list)`, `minOf(list)` | `list<T> -> T`, numeric elements | Issue #1884: the largest / smallest element. `NaN` follows `min`/`max` (the other operand wins; two NaNs stay `NaN`); an empty list yields the element type's zero value. Source `Math.max(...list)` / `Math.min(...list)`, and the bare `max(...list)` / `min(...list)` spelling |
| `compare(a, b)` | two scalars of one orderable kind, `int`/`float` mixing as numbers, `string` or `bool` | `-1`, `0` or `1`, the total order `list.sort` uses (ADR-132): numbers by value with `NaN` last, strings byte-wise and locale-independent, `bool` false < true. A record, a list or two different kinds is `TESSERA_IR_EVAL_TYPE` |
| `clamp(x, lo, hi)` | same typing as `min` | `min(max(x, lo), hi)` |
| `abs(x)` | `int -> int`, `float -> float` | Absolute value; the minimum `int` stays the minimum `int` |
| `floor(x)`, `ceil(x)`, `round(x)` | `float -> float` | Round toward minus infinity, plus infinity, or to nearest with ties away from zero |
| `toInt(x)` | `float -> int` | As in section 4.1 |
| `toFloat(x)` | `int -> float` | Exact conversion |
| `int(x)`, `float(x)`, `double(x)`, `int8_t(x)` to `int64_t(x)`, `uint8_t(x)` to `uint64_t(x)` | one numeric operand (a string, `bool`, list or record operand is `TESSERA_IR_TYPE`; any other operand count is `TESSERA_IR_MALFORMED`) | #1887 slice 5a: the explicit conversion, a call named after the target type (the `numeric_types.hpp` table); source `int32_t(x)`. Generated C++ is `static_cast<T>(x)` (`T` the table's C++ spelling). An integer operand converts modulo 2^N; a floating operand to an integer type truncates toward zero, and `NaN` or a value outside the target's range is undefined in C++. `float(x)` rounds to binary32 (nearest even), `double(x)` is exact. The evaluator holds only `int32_t` and `double`: it answers `int`, `int8_t`, `int16_t`, `int32_t`, `uint8_t`, `uint16_t`, `float`, `double`, reports an undefined float to integer conversion as `TESSERA_IR_EVAL_CONVERSION` (it never saturates), and reports `uint32_t`, `int64_t` and `uint64_t` as `TESSERA_IR_EVAL_UNREPRESENTABLE` for every operand |
| `length(x)` | `string -> int`, `list<T> -> int` | For a string, the number of Unicode code points; for a list, its element count |
| `formatNumber(x, decimals)` | `(int or float, int) -> string` | Fixed-point text with `decimals` digits after a `.` separator (`decimals` is clamped to 0..20), correctly rounded from the exact value of `x` with ties away from zero; no thousands separator; `NaN`, `Infinity`, `-Infinity` as in section 4.1 |
| `parseIntOr(text, fallback)` | `(string, int) -> int` | The strict whole-string parse (below); `fallback` when `text` does not parse |
| `parseFloatOr(text, fallback)` | `(string, float) -> float` | The strict whole-string parse (below); `fallback` when `text` does not parse |
| `hexToHsv(text, channel)` | `(string, int) -> float` | One channel of a hex colour (`#rgb`, `#rgba`, `#rrggbb`, `#rrggbbaa`; the `#` and surrounding ASCII space are optional): 0 the hue in degrees (0 for a grey), 1 the saturation, 2 the value, 3 the alpha, the last three as percentages, none rounded. `-1` for text that is not a hex colour or a channel outside 0 to 3, so validity is `hexToHsv(text, 0) >= 0`. Shared by the evaluator and generated C++ (`tessera::ui::hex_to_hsv`, `color_ops.hpp`) |
| `hsvToHex(h, s, v, a)` | `(number, number, number, number) -> string` | `#rrggbb` in lower case, or `#rrggbbaa` when the alpha byte is below 255. The hue wraps to 0..360, the percentages clamp to 0..100 and `NaN` reads as 0; bytes round to nearest. A hex colour survives `hexToHsv` then `hsvToHex` unchanged (apart from the normal form) |
| `regexTest(pattern, text)` | `(string, string) -> bool` | Issue #1884: true when `text` contains a match of `pattern` (source `/pattern/.test(text)`; a pattern is a compile-time string literal). Byte-wise bounded Thompson NFA shared by the evaluator and generated C++ (`tessera::ui::regex_test`): literals, `.` (not CR/LF), `^`/`$` whole-text anchors, classes with `\d \w \s` shorthands, groups, `|` and `* + ? {m,n}`; no flags, backreferences, lookaround or Unicode escapes (`TESSERA_JSX_LEX_INVALID_REGEX` at compile time). Named caps: pattern 256 bytes, 512 nodes, 1024 instructions, 64 classes, depth 32, repeat bound 64, `2^20` simulation steps; a step-cap overrun returns false. |
| `trim(s)`, `toUpperCase(s)`, `toLowerCase(s)` | `string -> string` | ADR-066 item 3. `trim` removes ASCII whitespace at both ends; the case folds change ASCII letters only and pass every other byte through, so the result is a pure function of the bytes |
| `startsWith(s, prefix)`, `endsWith(s, suffix)`, `includes(s, part)` | `(string, string) -> bool` | ADR-066 item 3 (`startsWith`), ADR-100 (`endsWith`, `includes`). Byte-wise and case-sensitive; the empty string is a prefix, a suffix and a part of every string. Case-insensitive matching is `includes(toLowerCase(a), toLowerCase(b))`. In source they are methods, `s.endsWith(x)`, with the receiver as the first argument; `includes(list, element)` (ADR-111) is membership of an element in a list: numbers compare by value, other values by identity of type and content, the empty list has no member, and generated code uses `==` on the element type; `unique(list)` (ADR-111 item 4, `new Set(list)`) keeps the first of each equal element in order, by the same equality |
| `mapOf(k1, v1, k2, v2, ...)` | `(string, V, ...) -> map<string,V>` | ADR-111 item 4: a map literal; zero arguments is the empty map, a repeated key keeps its first position and its last value. Valid only where the target type is known (a state initial, a setter argument); elsewhere codegen reports `TESSERA_CODEGEN_UNSUPPORTED` |
| `isArray(value)` | `(V) -> bool` | ADR-140 section 2 (#1796): `Array.isArray(value)`, true for a list, a tuple or a JSON array, false otherwise (interpreted tier only; source `Array.isArray(...)`) |
| `mapGet(m, k)`, `mapHas(m, k)` | `(map<string,V>, string) -> V` / `bool` | A read is total: an absent key reads as the zero value of `V` (`0`, `""`, `false`, an empty list, a default record), so a port tests `mapHas` first when absence matters. Source `m[k]` (a key that is not a number literal) and `m.get(k)`; `m.has(k)` lowers to `includes(m, k)` because the front end has no types, and codegen emits the map lookup when the receiver is a declared map. The evaluator holds a `MapValue` with insertion-ordered entries: a literal map infers the absent zero from its first value, and a `useState<Record<string, V>>` / `useState<Map<string, V>>` cell seeds it from the declared type; an empty map with neither has no zero type yet and reads null. ADR-140 section 2: the evaluator also reads a JSON object or record member with `mapGet`/`mapHas`, so `key in object` narrows a dynamic object |
| `mapSet(m, k, v)`, `mapDelete(m, k)` | `(map<string,V>, string[, V]) -> map<string,V>` | The write-by-copy forms: a changed copy, the argument is not modified. An existing key keeps its position, a new key is appended. Source `{ ...m, [k]: v }`, `new Map(m).set(k, v)`, `new Map(m).delete(k)`; a literal base folds into one `mapOf` |
| `mapKeys(m)` | `map<string,V> -> list<string>` | The keys in insertion order. Source `Object.keys(m)`; its count is `length(mapKeys(m))`, and a loop can walk the keys directly (`for (const k of Object.keys(m))`, `Object.keys(m).map(...)`). A direct loop over a map reference (`for (const k of m)`, `m.map(...)`) lowers to `mapKeys(m)` at the front end (issue #1533 follow-up), so the IR sees one source |
| `qrPath(value, level)` | `(string, string) -> string` | SVG path data of the QR symbol of `value` in a 1000 by 1000 square with its quiet zone, `level` `L`, `M`, `Q` or `H` (anything else reads as `M`); empty for an empty value and for one no symbol holds. Generated code calls `tessera::ui::qr_path` |
| `mapValues(m)` | `map<string,V> -> list<V>` | Issue #1533 follow-up: the values in insertion order. Source `Object.values(m)`; its count is `length(mapValues(m))`, and a loop can walk the values directly (`for (const v of Object.values(m))`, `Object.values(m).map(...)`) |
| `slice(s, start[, end])`, `toFixed(x, decimals)` | string / number forms | ADR-066 item 3; the list form of `slice` is the `listSlice` kind. The string form counts **bytes**, not JavaScript's UTF-16 code units: `s` is the UTF-8 text a generated `std::string` holds, the bounds index into its bytes, and a bound inside a multi-byte character returns the raw bytes (see the clamp note below). In source, `s.slice(a, b)` lowers to this form when the receiver is a string literal, a template, a `+` with a string side, or a name with a declared `string`/`optional<string>` type (a `useState<string>` cell, a prop, an annotated `const`); a declared `list<...>` receiver and every other receiver keep the `listSlice` form, so a slice that lowered as a list slice still does, byte for byte |

**Interpreted-tier standard-library calls.** ADR-140 section 3.3 (#1798) adds the canonical
`Call` names of [`interpreter-stdlib-v1.md`](interpreter-stdlib-v1.md) (Array, String, Math,
Number, JSON, Object, Date and Intl): the validator allowlists them, the evaluator answers them
with the host clock/locale/random seams, and generated C++ never sees them because compiled
lowering keeps its subset rejections. Each call charges one budget step plus the element/token
steps it reports, and its result is checked against `max_value_bytes`.

**String `slice` bounds clamp, in bytes.** Both bounds clamp into `[0, size]`, and the end clamps
to at least the start, so an out-of-range bound is never an error: a negative bound reads as
`0` (not JavaScript's count-from-the-end), an oversized bound reads as the size, and `[start, end)`
with `end < start` after clamping is empty. The unit is the byte of the UTF-8 text, so
`"héllo".slice(0, 2)` is the two bytes `h` and the first byte of `é` — a deliberate divergence
from JavaScript's UTF-16 code-unit `slice`, accepted because the generated `std::string` and the
evaluator share one byte rule and a port that needs code-point slicing writes `length` first.
`toFixed` shares the row only as a formatting neighbour; it takes a number, not a receiver.

The parse behind `parseIntOr`/`parseFloatOr` (issue #803) is **whole-string, not a leading scan**:
`text` is trimmed of ASCII whitespace, then must be *entirely* a number — an optional `+`/`-` sign
and decimal digits, with at most one decimal point for the float form — or the result is `fallback`.
This is the deliberate difference from JavaScript's `parseInt`, whose leading scan reads `12` out of
`12abc`: a ported form field holds exactly such text, and silently taking a prefix of it is the
mistake the `Or` form exists to avoid. There is no exponent, no hex, no digit separators — `"1e3"`
and `"0x10"` are unparseable text, because reading them as `1000` and `16` would be a silent
reinterpretation. Out of range **saturates** to the type's limit rather than falling back: the
string *is* a number, and the fallback is for the not-a-number case only. The fallback's type must
match (`parseIntOr` takes an `int`, `parseFloatOr` a `float`), so the generated C++ calls the same
instantiation the evaluator does and never truncates silently.

Adding a function to this table is a change to this specification and to the evaluator and the code generator together. Functions that depend on locale, time, randomness or the environment are never allowed.

### 4.3 Record values (additive, ADR-051)

```json
{ "kind": "record", "type": "Size",
  "fields": [ { "name": "w", "value": { "kind": "literal", "value": 1 } },
              { "name": "h", "value": { "kind": "literal", "value": 2 } } ] }
```

- `type` is a record declared in `types` (section 2.2). A payload record is framework data and has no
  record value (`TESSERA_IR_UNSUPPORTED`); an undeclared name is `TESSERA_IR_UNKNOWN_TYPE`.
- `fields` lists **every non-optional member exactly once, in member order**; an optional member may
  be omitted (its value is empty in the generated aggregate). A missing, duplicate or unknown field
  is `TESSERA_IR_RECORD_VALUE`; so is a field value whose type is not the member's, and fields
  written out of member order are `TESSERA_IR_ORDER`.
- Each `value` is an Expression of the member type. **First slice:** a field value is a literal, a
  nested `record` of literals, or an `array` of literals of the member element type. A `ref` or any
  other dynamic Expression in a field is `TESSERA_IR_UNSUPPORTED` until a later slice; the field is
  still an Expression in the format, so allowing dynamic values later is not a format change.
- No spread, no computed keys, no shorthand with a function value (the rule of
  [`jsx-subset-v1.md`](jsx-subset-v1.md) section 8.3 is unchanged) — a record literal is the plain
  form. A `recordUpdate` (issue #1533) is the spread form and is accepted in the same record
  positions: the base supplies the omitted members, and the written fields follow the same member
  rules. That includes an element of a `list<Record>` value (a `useState` initial, a field, or a
  `list<Record>` prop argument): each element is a `record` or a `recordUpdate` of the element record.
- **Where a record value is allowed.** Only a `useState` initial of a record type, a prop default of
  a record type, a field of another record value, or (ADR-103, below) a record-typed prop of a Component node. A record
  value anywhere else (a binary operand, a condition, a template part, an event payload) is `TESSERA_IR_RECORD_VALUE` and only its members
  take part. A `list<Record>` `useState` initial is an `array` of `record` or `recordUpdate` values
  of the element record (ADR-134), each validated like a record initial; a `listIndex` fallback is a
  record-value position too.
- **Component props (ADR-103).** A prop of a Component node whose callee declares it as a record, a
  `list<Record>` or an `optional<Record>` is a fourth record-value position. The value is a `record` of exactly
  the declared record (an `array` of them for a list), validated like a prop default but with the caller's
  scope and loop names, since a field may be a pure expression of the caller. A record value on any other prop
  is still `TESSERA_IR_RECORD_VALUE`. A field of a `list<Record>` member holds an `array` of `record` or
  `recordUpdate` values of the element record. The lowering knows the callee's type from a project-wide table of declared props, so
  the callee may be in another file.
- **Dotted members.** A dotted `ref` into a declared record must name a member the record has
  (`TESSERA_IR_UNRESOLVED` otherwise), through any `optional<T>` wrapper; a `list<T>` member is not
  indexable in V1 (`TESSERA_IR_UNRESOLVED`). A dotted ref into a payload record is not member-checked
  (section 9.1).
- **Additive.** The expression kind is optional and `irVersion` stays `1` (section 12); a module
  without a record value is byte-identical to the IR before it existed.

### 4.4 Resource references (additive, ADR-067)

A component that calls `useResource` lists one `resources` entry per call (`id` `res::<name>`, `service`
a declared `svc::` id, `method`, optional `suspend`, `key`, `source`; [`ir-v1.md`](ir-v1.md) section 2).
Three dotted references read it, and only these three resolve; the bare id is a record and is
`TESSERA_IR_UNRESOLVED`:

| Reference | Value |
|---|---|
| `res::<name>.status` | `string`: `idle`, `loading`, `refreshing`, `success` or `error` (`Stale` is never produced) |
| `res::<name>.data` | the service method's result, absent data reads as the IR zero value. With the resource's optional `type` (`int`, `float`, `bool`, `string`, or a declared record alone or in `list<>`/`optional<>`, #1525) it is typed: a scalar, or a value whose fields are read as `res::<name>.data.<field>` (member-checked against the record) and whose list is a list-template source; without one the validator does not member-check it and codegen reports `TESSERA_CODEGEN_UNSUPPORTED` |
| `res::<name>.error` | `string`: the failure message of the last fetch, empty until a fetch fails (generated for every resource, with or without `type`) |

- `key` is a scalar expression or an anonymous `record` of scalar expressions of state, props and
  environment values, compared by value; a list, a nested record or a `res::` reference in a key is
  `TESSERA_IR_UNSUPPORTED`, an undeclared `service` is `TESSERA_IR_UNRESOLVED`.
- Coverage: a `suspend: true` resource must be read inside a `Suspense` child subtree of the same
  component (any `res::<name>.*` reference there; the nearest boundary covers it), and its `.data`
  must not be read outside every boundary (the fallback is outside). Otherwise
  `TESSERA_SUSPENSE_NO_BOUNDARY`. A boundary covers at most 8 suspending resources
  (`TESSERA_SUSPENSE_TOO_MANY_READS`). `ir::collect_suspense_reads` is the one implementation the
  validator, the evaluator and codegen share.
- Evaluator and codegen: the evaluator reads `.status` from the bound `PendingSession`; codegen
  generates `.status` only (`.data`/`.error` are `TESSERA_CODEGEN_UNSUPPORTED` until the result
  type has a source). The writer omits `resources` when empty.

### 4.5 Observable references (additive, ADR-050 open question 6)

A component that calls `useObservable` lists one `observables` entry per call (`id` `obs::<name>`,
`service` a declared `svc::` id, `member`, `type`, `source`; [`ir-v1.md`](ir-v1.md) section 2).
`obs::<name>` reads the observable's current value, typed by `type`, and `obs::<name>.<field>` reads
a field of a record-typed one (checked like any dotted record read, section 4.3). The value is
read-only. Codegen reads it through the generated `obs_<name>_value()` (the zero value before the
service is attached) and depends the binding on the observable's own dirty bit; the evaluator reads
the id from its scope, like any cell. The writer omits `observables` when empty
([`observable-render-read.md`](../design/observable-render-read.md)).

### 4.6 Evaluator budget (ADR-140 section 5, issue #1802)

The evaluator runs interpreted units under an `Evaluator::Budget` contract with three caps:
`max_steps` charges loop iterations, list-operation element evaluations, standard-library calls
(one step each plus reported element/token steps) and stored values since
`reset_steps()`; `max_value_bytes` counts a stored value recursively (16 bytes per value plus
string, field and entry bytes); `max_depth` caps expression nesting. A zero field disables that
cap; the fixed `kMaxDepth` (256) safety cap always remains for depth. The defaults are the
interpreted-unit contract — 64 KiB of value bytes, 10,000 steps and depth 128 — installed by a
default-constructed evaluator; `Budget::unlimited()` is the explicit opt-out for a caller that
needs the old unbounded evaluation. `Evaluator::budget()` reports the installed contract and
`Evaluator::steps()` the counter; a host resets steps per dispatch. Exceeding steps or value bytes
is `TESSERA_IR_EVAL_BUDGET`, exceeding depth is `TESSERA_IR_EVAL_DEPTH`, and a refused action or
store leaves no partial write. A host that evaluates many expressions of untrusted source also sets
a `WorkMeter`, a total that `reset_steps()` does not restart; past it every evaluation is
`TESSERA_IR_EVAL_BUDGET`. The budget bounds the evaluator, not the language: generated C++
has no equivalent cap, so the differential property of sections 4.1 and 4.2 holds for programs
inside the budget.

## 5. Loop

```json
{
  "kind": "loop",
  "item": "item",
  "index": "index",
  "source": { "kind": "ref", "id": "state::rows" }
}
```

The `loop` is a field of the node it repeats; the key is that node's `key`:

```json
{ "kind": "View", "id": "node::10", "key": { "kind": "ref", "id": "item.id" }, "loop": { "kind": "loop", "item": "item", "index": "index", "source": { "kind": "ref", "id": "state::rows" } }, "children": [] }
```

- `source` is a list `ref`, or a `listFilter`/`listSlice`/`listSort`/`listMap`/`listConcat`/`unique`
  whose own list is (recursively) an allowed source, or a `mapKeys(m)`/`mapValues(m)` call (issue
  #1533). A `listFilter`/`listSlice`/`listSort`/`listConcat`/`unique` keeps the element type of
  its first list part, so its element type is the element type of its innermost `ref`; a
  `listMap`'s element type is its element expression's type, `mapKeys`'s is `string`, and
  `mapValues`'s is the map's value type `V`. An `array` of
  literals of one type (`string`, `bool`, `int`, `double`) is itself a source and has that element
  type; generated C++ builds it once, shared by every instance. A `listConcat`
  starting with an `array` is a source only when every part is such a list of one same type. Anything else —
  a scalar literal, another call, a conditional, a `binary`, a `recordUpdate`, a `listReduce` — is
  `TESSERA_IR_UNSUPPORTED`. A virtual collection's item template (section 3.5) additionally stays
  `ref`-only.
- The node's `key` is required for dynamic lists; a missing key is a hard error.
- The node that carries `loop` and its subtree are the template; `item`/`index` are local refs.
  They are distinct valid local names (no dots), and the source is an existing list reference or a
  derivation of one.
- No nested dynamic loops beyond depth 2 in V1.
- `windowing` (additive, omitted when empty, `irVersion` stays `1`; [ADR-087](../../decisions/ADR-087-dormant-subtrees-and-windowing.md)
  amendment 1) is `auto` or `on` when the compiler decided the list is windowed: codegen then realizes
  only the rows around the viewport of the nearest scrolling ancestor, with two spacers for the rest.
  `auto` keeps every row of a list at or below the run-time threshold; `on` windows at any size. Any
  other value is `TESSERA_IR_LOOP`. It has no meaning on a virtual collection's item template, which
  already owns its window.

## 5.1 ErrorBoundary

```json
{
  "id": "node::err",
  "kind": "ErrorBoundary",
  "props": {
    "resetKey": { "kind": "ref", "id": "state::route" },
    "maxAutoRetries": 0,
    "catchEvents": true
  },
  "events": { "onError": "bind::on_error" },
  "fallback": { "kind": "View", "id": "node::fallback", "children": [] },
  "children": [
    { "kind": "View", "id": "node::child", "children": [] }
  ]
}
```

- `fallback` is required (one node subtree).
- `children` is exactly one subtree in V1; wrap siblings in a `View`.
- `onError` is optional and must resolve to a binding.
- `resetKey` is optional; any value change resets the boundary.
- Nested boundaries are allowed; nearest catches first.
- The boundary is not painted and does not affect layout.
- Semantics/exception policy: [`error-boundaries-v1.md`](error-boundaries-v1.md).

## 5.2 Suspense

```json
{
  "id": "node::s",
  "kind": "Suspense",
  "fallback": { "kind": "Text", "id": "node::fb", "text": { "kind": "literal", "value": "Loading" } },
  "children": [
    { "kind": "View", "id": "node::list", "children": [] }
  ]
}
```

- The shape of `ErrorBoundary` without `props` and `events`: `fallback` is required (one node
  subtree, no `condition`, no `loop`), `children` is exactly one subtree, and nothing else is allowed
  on the node (no `resetKey`, no `onError`, no timeout in V1).
- Nested boundaries are allowed; a suspending read is covered by the nearest enclosing boundary of its
  own component tree.
- The boundary is not painted and does not affect layout. Semantics, the `resources` list and the
  diagnostics: [`pending-ui-v1.md`](pending-ui-v1.md).
- A `set` action may carry `"transition": true` (written only when true; `TESSERA_IR_TRANSITION` on anything but a state setter).
- Additive: `irVersion` stays `1`. A `.tsx` `<Suspense fallback={...}>` element lowers to this node;
  `lazy(() => import(...))` produces no IR of its own; each instance of the resolved component carries
  `lazy: true` (ADR-121: lazy initialization, never code loading).

## 6. Binding

```json
{
  "id": "bind::on_click",
  "component": "comp::Counter",
  "kind": "event",
  "source": { "file": "ui/Counter.tsx", "offset": 240, "length": 15, "line": 12, "column": 5, "endLine": 12, "endColumn": 20 },
  "region": "on_click"
}
```

| Field | Type | Notes |
|---|---|---|
| `id` | string | `bind::<id>`, globally unique |
| `component` | string | Owning component id |
| `kind` | string | `state`, `effect`, `ref`, `animated`, `event`, `logic` |
| `source` | SourceSpan | Annotation location |
| `region` | string | Binding id (without `bind::`); the name of the required developer-class member, see [ADR-040](../../decisions/ADR-040-generated-base-and-developer-class.md) |

A binding for a native handler may also carry its signature and preview body
([`jsx-subset-v1.md`](jsx-subset-v1.md) section 9.3), all optional:

| Field | Type | Notes |
|---|---|---|
| `params` | `{ name, type }[]` | Typed parameters, in order; the C++ stub uses them |
| `returnType` | string | IR type; absent means `void` |
| `preview` | `{ actions, return }` | `actions` as in section 2.1; `return` is an optional Expression for a non-`void` handler. Absent when the handler has no preview body |

`kind` must match the use: an event binding is named by a node `events` entry, and an effect (and
its cleanup) is named by `effects[].handler`/`cleanup`. Binding ids are stable across regeneration.
Renames go through a reviewed edit of the marker and the member; there is no merge step and no
migration tool. See
[`developer-workflow.md`](../guides/developer-workflow.md).

## 7. Stylesheet references

```json
{ "id": "css::app", "path": "ui/app.css", "hash": "sha256:..." }
```

The IR does not embed raw CSS. The build-time style engine compiles CSS to a rule table keyed
by stable rule ids; generated C++ references those ids/classes. Runtime uses the same computed
style semantics. See [`stylesheet-v1.md`](stylesheet-v1.md).

## 8. Source spans

```json
{ "file": "ui/Counter.tsx", "offset": 240, "length": 15, "line": 12, "column": 5, "endLine": 12, "endColumn": 20 }
```

| Field | Type | Meaning |
|---|---|---|
| `file` | string | Project-relative path, POSIX separators |
| `offset` | integer | Byte offset of the first byte of the span in the UTF-8 file, 0-based |
| `length` | integer | Length of the span in bytes |
| `line`, `column` | integer | Start position, 1-based |
| `endLine`, `endColumn` | integer | End position (exclusive), 1-based |

- A column counts Unicode code points from the start of the line (not bytes, not UTF-16 units).
- A leading UTF-8 byte order mark counts in `offset` (offsets are file byte offsets) and is not a
  column: the first character after it is column 1.
- `offset` and `length` are required so that tools (the designer patch writer, [`designer-protocol-v1.md`](designer-protocol-v1.md) section 3.1) can edit text exactly. The examples of sections 2, 3 and 13 show full spans. Other examples in this document are fragments that omit `source` fields; the emitted IR contains them on every component, node, binding and effect.
- Source spans are required on components, nodes, bindings, effects and diagnostics. A node's span covers its whole JSX element (opening tag through closing tag). A component's span covers its whole function declaration. A record type's span covers its declaration (section 2.2).
- Generated C++ may carry `#line`-style source maps after V1 (open question, section 14); V1
  emits a sidecar map.

## 9. Validation

Hard errors:

- `irVersion` missing/unsupported
- duplicate component/node/binding ids
- unresolved `ref`/`binding`/node targets
- unsupported node kind, type, operator, or callee; ADR-140 types `unknown` and `tuple<T1,...>`, unary `typeof`, `isArray`, `typeGuard` (parameter bound) and `checkCast` (declared type target) are accepted, with their operand shapes checked
- `ErrorBoundary` or `Suspense` missing `fallback`, more/less than one child subtree, or (for
  `ErrorBoundary`) unresolved `onError` binding
- missing/duplicate `componentId`/`uiId`, `automationId != uiId`, or a 64-bit ID collision
- unknown/non-literal `element`, unknown element prop/event, missing shader, or `CustomElement`
  with children
- `TextInput`/`TextArea` with children or unsupported props/event payloads
- dynamic component types, context
- missing list key or a loop source that is not a list ref or a `filter`/`slice`/`sort`/`map`/spread/Set/`mapKeys`/`mapValues` derivation of one; a loop
  `item`/`index` that is empty, dotted or equal (`TESSERA_IR_LOOP`); a virtual collection without an
  `itemTemplate`, an item template without its `loop`, a condition on it, or a derived item-template
  source (`TESSERA_IR_VIRTUAL`)
- a field outside its node kind (`text` on a non-`Text` node, `style` on a `Component` node), a
  template or non-bool literal `condition` (`TESSERA_IR_CONDITION`), or an `ErrorBoundary` fallback
  with `condition`/`loop`
- an inline span violation: a non-span `Text` child, a non-literal span `text`, a nested span, a
  disallowed span field, or a span count/byte cap (`TESSERA_IR_SPAN`, section 3.6)
- a binding whose `kind` does not match its use (`TESSERA_IR_BINDING`)
- binding annotation without a matching IR use, or vice versa (a binding no event or effect uses
  is this error, not a warning)
- unresolved or duplicate `handler::` id, an `events` value that is neither a `bind::` nor a
  `handler::` id, a `Component` node with an unresolved `component`, an unknown prop, or a prop or
  event the referenced component does not declare
- a `Component` node with `children` whose component has no `children` prop; a `Slot` outside a
  component with a `children` prop, a second `Slot`, a `Slot` with props, style, events, key,
  condition, loop or children, a `Slot` as the component root, or a `Slot` inside a `loop` template
  or inside another component's slot content
- a component reference cycle (a component whose tree reaches itself), `TESSERA_IR_CYCLE`
- **records (section 2.2, ADR-051):**
  - a type name that is not a primitive, `callback`, `children`, a declared record or a payload
    record (`TESSERA_IR_UNKNOWN_TYPE`) — this replaces the old "any identifier is a record type"
    rule of section 11
  - a `record` value whose `type` is not in the table (`TESSERA_IR_UNKNOWN_TYPE`), or is a payload
    record (`TESSERA_IR_UNSUPPORTED`)
  - a missing, duplicate or unknown field, a field value whose type is not the member's, or a
    record value in a position other than a `useState` initial, a prop default or a field of another
    record value (`TESSERA_IR_RECORD_VALUE`)
  - a record that contains itself, directly or through other records (`TESSERA_IR_TYPE_CYCLE`)
  - a record member of type `callback` or `children` (`TESSERA_IR_UNSUPPORTED`)
  - a dotted `ref` to a member the record does not have (`TESSERA_IR_UNRESOLVED`)
  - two entries with the same record name (`TESSERA_IR_DUPLICATE_ID`)
- non-deterministic ordering/ids

Warnings: unused ref/state; a binding present in existing code but not in generated IR
(rename/removal); deprecated fields; **a declared record no component uses** (`TESSERA_IR_UNUSED_TYPE`,
section 2.2).

### 9.1 Writer and validator coverage (slices 6 to 9)

Every construct lowering emits is written; structural invariants are validated. Goldens
`tests/golden/ir/{counter,rich}.json` are re-baselined deliberately with `ir_json_tests --write`; a
full IR reader is still deferred (jsx-ir-lowering decision 15), so round-trip tests compare canonical
text, not a re-parsed model.

| Construct | Writer | Validator |
|---|---|---|
| `condition` | expression object | boolean-valued shape (`TESSERA_IR_CONDITION`) |
| loop `item`/`index`/`source`/`key` | `loop` object; `index` when present | distinct local names, source is a ref or a `filter`/`slice`/`sort`/`map`/spread/Set/`mapKeys`/`mapValues` derivation of one, key required, depth 2 |
| `Component` reference | `component`, props, events, slot `children` | target resolves, no `style`, children only when the target declares the `children` prop, no reference cycle (`TESSERA_IR_CYCLE`) |
| `Slot` | `kind` only (a bare position marker) | at most one per component, only with the `children` prop, no payload, not the root, not in a loop template or slot content (`TESSERA_IR_SLOT`) |
| `VirtualList`/`VirtualGrid` `itemTemplate` | the template node with its `loop` and `key` | one static template, its loop source is a list ref, its key is required, no `children`/own `loop`, no condition (`TESSERA_IR_VIRTUAL`, `TESSERA_IR_LIST_KEY`) |
| text, style/className, events, `fallback` | `text`/`style`/`props`/`events`, fallback node | `text` only on `Text`; event ids resolve to event bindings; fallback static |
| inline spans | `Text` children with literal `text`; parent has no `text` | children are all spans, literal text, no nested span or disallowed field, count/byte caps (`TESSERA_IR_SPAN`) |
| `types` (record table) | the `types` array, sorted by `name`, omitted when empty; `members` with `optional` only when true | id is `type::<name>`, unique names and members, sorted order, span, a value member type (`TESSERA_IR_UNSUPPORTED` for `callback`/`children`), every named record declared (`TESSERA_IR_UNKNOWN_TYPE`), no cycle (`TESSERA_IR_TYPE_CYCLE`), unused warning (`TESSERA_IR_UNUSED_TYPE`) |
| `record` value | `kind`, `type`, `fields` in member order, each value an expression object | declared record type, every non-optional member once in member order, no duplicate/unknown field, member-typed field values, three allowed positions, a literal/nested-record/array-of-literals value (`TESSERA_IR_RECORD_VALUE`, `TESSERA_IR_UNSUPPORTED`, `TESSERA_IR_UNKNOWN_TYPE`) |
| `Stage` / `Stage3D` | `kind`, `element` (a `Stage3D`), catalog `props`, `Stage3D` `children` | child kinds, no style/events/text/key/condition/loop on a `Stage3D` (`TESSERA_IR_STAGE`), clock refs only in `Stage3D` props and only the three fields (`TESSERA_IR_STAGE_CLOCK`), a clock reading prop inside the frame grammar and at most 64 ops (`TESSERA_IR_STAGE_FRAME`) |
| dotted `ref` member | the `id` string with its `.member` path | the base resolves, and every segment is a member of the declared record (`TESSERA_IR_UNRESOLVED`) |
| `listIndex` | `list`, `index`, `field` when present, `fallback` | three operands, a literal index is an `int`, `field` is dotted names (`TESSERA_IR_MALFORMED`); a declared list is a value list (`TESSERA_IR_SLOT` for `list<element>`, `TESSERA_IR_UNSUPPORTED` otherwise) whose `field` names members (`TESSERA_IR_UNRESOLVED`) |
| dynamic expressions and function values (ADR-140) | `typeof` unary, `isArray` call, `typeGuard`, `checkCast`, `lambda`, `invoke`, `componentRef`, `element`, `componentExpr`/`dynamic`/`spreadProps` | operand counts, `typeGuard` binds `param` only in its predicate, `checkCast` target validates as a type, `lambda` params unique and in scope, `componentRef` resolves, `componentExpr` only on `Component`, `dynamic` only on `Dynamic`, `spreadProps` only on `Component` (`TESSERA_IR_MALFORMED`/`TESSERA_IR_UNRESOLVED`/`TESSERA_IR_UNSUPPORTED`) |

Deliberately not covered: intrinsic prop/event schemas (the IR is a leaf and does not link
`tessera_schema`), the `Children` type of a prop other than the `children` declaration, a dotted
`ref` into a framework payload record (its member table is element-schema data: `TextChangeEvent` and
friends are declared by `tessera_schema`, not by the module), and a re-parsed reader (section 9.1
note above).

## 10. Codegen mapping

| IR | Generated C++ |
|---|---|
| Component | struct/class with state/effect/ref/animated members |
| `Component` reference | a generated host node (element kind `Component`) plus one member of the referenced component's struct, built by the caller; the instance owns its own state and lifecycle (`mount`/`update`/`unmount` are driven by the caller) |
| `Slot` | the callee's `build(parent, slot)` overload attaches the caller's slot nodes at the Slot position; the caller builds that content with its own state/props/handlers |
| Node | `std::make_unique<Node>(id)` + setters/add_child |
| Text | text node + style + text layout binding |
| Inline spans | the parent `Text` node gets the concatenated paint text plus one span entry per child (span node id and byte range); each span is emitted as a child scene node with its class/style/role/events so the runtime resolves its run style through the normal cascade |
| Event binding | `on_event` dispatch to the developer-class member named by the binding id |
| ErrorBoundary | boundary state + guarded child build/update/effect/event + fallback subtree |
| Suspense | two subtree slots, a live pointer and the read slots of the boundary ([`pending-ui-v1.md`](pending-ui-v1.md) section 10) |
| Conditional | `if` around node creation/update |
| Loop | keyed list update/rebuild |
| `VirtualList`/`VirtualGrid` | a fixed container node with generated geometry constants (`itemSize`/`estimateSize`/`overscan`/`gap`, grid row height/columns), a bounded realized-window item table, `apply_virtual_<n>(first, last)` (keyed reconciliation and changed-item repaint), and the generated `scroll_virtual_<n>(scroll_offset, viewport_extent)` entry point, which owns the runtime geometry, refines realized-item measures, re-anchors the offset and dispatches `onScroll`/`onEndReached`; the host may still compute `[first, last)` itself and call `apply_virtual_<n>` with its own geometry |
| Ref | `Node*` member + assignment after creation |
| Animated value | `AnimationController`/`Tween` member |
| Style token | property id/value or stylesheet class reference |
| Record type | one aggregate `struct` per declared record in the per-module `<module>_types.hpp`, members in declaration order with an `optional` member as `std::optional<T>`; included by each generated component header that names a record (ADR-051 section 5 and its implementation note) |
| `record` value | designated aggregate initialization `Size{.w = 1, .h = 2}`, as a prop field default and as a state initial |
| Handler context | a generated carrier struct in `<module>_types.hpp` holding the context data plus each handler's provider `void*` and static thunk; a `callContext` action tests the thunk and calls it (issue #1612) |

A record type and a `record` value are emitted as above (ADR-051 slice 4). The struct lives in one
per-module `<module>_types.hpp` rather than in the first using component's header, because ADR-040
base mode has a generated header include the child's *developer* `.hpp`, never another component's
`.g.hpp`. Designated initialization makes the member order and names compiler-checked. A module
without records emits no such header and no extra include; equality, hashing and snapshots are not
generated for a record in this slice, so a record state change always schedules an update and a
record cannot be an effect dependency.

## 11. Determinism

- Components sorted by source path, then name; nodes in source order; bindings sorted by id; record
  types sorted by name.
- No timestamps, absolute paths, random ids, or hash-map iteration.
- JSON snapshot output is stable (sorted keys in tests).
- The writer omits empty optional fields (examples that show `[]` or `{}` are only explicit);
  `components`, `bindings` and `stylesheets` are always written, and `types` is written only when a
  record is declared.
- A type name resolves against the module's `types` table and the framework's predeclared payload
  records (section 2.2); any other identifier is `TESSERA_IR_UNKNOWN_TYPE`. Repeated compilation of
  the same input is byte-identical.

## 12. Versioning

- `irVersion: 1` is the only accepted version in V1.
- Adding optional fields or kinds keeps v1 (precedent: `Component`, `Slot`, inline spans, and now the
  optional `types` array and the `record` expression of section 2.2/4.3, ADR-051); an unknown kind is
  `TESSERA_IR_MALFORMED`. Changing meaning or removing fields bumps the version, with a migration.
  Codegen rejects unsupported versions with `TESSERA_IR_VERSION`.
- The record additions are **additive and optional**: a module that declares no record writes exactly
  the bytes it wrote before them (`irVersion` stays `1`, and `tests/golden/ir/{counter,rich}.json` are
  unchanged). An `irVersion` 1 consumer that does not know `types`/`record` would reject a module that
  uses them; in V1 the compiler and the evaluator ship together, so that is the accepted risk
  (ADR-051, owner decision).
- The `Suspense` kind, the `transition` flag and the component `resources` list (sections 4.4, 5.2) are
  additive and optional on the same terms: a module without them writes the same bytes as before
  (`tests/golden/ir/resource.json` is the one golden that has them).
- The `Overlay` kind (ir-v1.md section 3.7, ADR-081) is additive on the same terms: it adds a kind and
  no field, so `irVersion` stays `1` and a module without one writes the same bytes as before.
- ADR-140 dynamic expressions (`typeof`, `isArray`, `typeGuard`, `checkCast`, `lambda`, `invoke`, `componentRef`, `element`), the `Dynamic` node kind, dynamic-component fields and the module `dynamicFeatures` list are additive and optional: a module without them writes the same bytes as before (`irVersion` stays `1`). Codegen rejects them as interpreted-tier only (`TESSERA_CODEGEN_UNSUPPORTED`).
- The `Stage` and `Stage3D` kinds, the `stage::clock.*` references and the frame functions (ir-v1.md section 3.8,
  ADR-126) are additive on the same terms: no new field, `irVersion` stays `1`, and a module without a Stage writes
  the same bytes as before. A consumer that does not know the kinds rejects the module (`TESSERA_IR_MALFORMED`).
- Versions of all schemas are tabulated in [`versioning-v1.md`](versioning-v1.md).
- Snapshots and `bindings.json` record the IR version.

## 13. Example: Counter

The worked Counter example (a complete `ir.json`) lives in [`ir-v1-example.md`](ir-v1-example.md) to
keep this normative spec under the size limit.

## 14. Open questions

- Virtual collection data source/paging and nested virtualization
  ([`virtualization-v1.md`](virtualization-v1.md)); source-map format and `#line` emission; whether
  styles are inlined as tokens or referenced by compiled rule ids.
- Expression extensions beyond the functions of section 4.2 (a locale-aware or Unicode-aware case
  fold, a regular-expression match, `indexOf`); locale-aware formatting.
- Incremental IR diffs for hot reload.
- Record values: the dynamic field values the first slice rejects (section 4.3). A `list<record>`
  value is an `array` of `record` values (a member, a prop argument or a state initial, ADR-103 and
  ADR-134); a prop bound to a list the caller holds is compared in place and copied only on change.
