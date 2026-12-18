# Porting React + Vite helper functions and utility modules

For a developer porting a React + Vite project that keeps project-written helpers such as
`utils/format.ts`, `function formatPrice(...)` or a `useFormatters()` hook. It maps each shape onto
what the TSX subset can express today, shows four worked examples, and lists the diagnostics the port
will hit.

The one rule: **a helper does not run unless the compiler inlines it.** Tessera compiles TSX to IR
and then C++ with no JavaScript runtime ([ADR-024](../../decisions/ADR-024-native-first-boundaries.md)),
so a helper body that is not inlined at build time has nowhere to run. There is no module object, no
`import` that loads code at run time, and no call the generated app can make into a helper.

This is a moving target. [ADR-058](../../decisions/ADR-058-react-vite-port-compatibility-tiers.md)
section 4 says project helper modules need their own decision; section 5 item 5 lists "project
helper modules" as not started, tracked by issue
[#552](https://github.com/thnak/Tessera/issues/552). The general form is
[ADR-128](../../decisions/ADR-128-pure-helper-modules.md) (proposed). Until it lands, the `use*`
custom-hook form in example (c) is the closest pure-function workaround; it is not the final API and
should be replaced when ADR-128 ships.

## 1. What works, and what does not

| Shape in the React project | Today | What to do |
|---|---|---|
| A call to an allowlisted pure function (`min`, `max`, `clamp`, `abs`, `floor`, `ceil`, `round`, `toInt`, `toFloat`, `length`, `formatNumber`, `parseIntOr`, `parseFloatOr`, `unique`) | Compiles in the front end and the designer evaluator | Import the name from `"tessera"` and call it, example (a). `formatNumber` codegen is deferred today, see section 4 |
| A string/number method on the allowlist (`s.trim()`, `s.toUpperCase()`, `s.endsWith()`, `s.includes()`, `s.slice()`, `n.toFixed()`) | Compiles and emits `tessera::ui::string_*` | Call it as a method, not a free function, example (a) |
| A regular-expression check `/pattern/.test(text)` (issue #1884) | Compiles and emits `tessera::ui::regex_test` for the supported byte-wise subset | Write the pattern inline; flags, backreferences and lookaround are rejected at compile time |
| A literal (or a pure combination of literals) shared across files | Compiles; evaluated at compile time; importable | Hoist it to a top-level `export const`, example (b) |
| A small pure function in the same file as the component | Use a `function useX(...)` custom hook called at component top level | Example (c), first snippet |
| A small pure function reused **across files** | No working form yet: cross-file hook imports are not implemented, and helper modules are ADR-128/#552 | Duplicate the `use*` hook in each file until ADR-128 lands, example (c) |
| A same-file lowercase `function helper(...)` | Parsed as a helper, but its **body is skipped and not lowered**, so it is not callable ([`parser_component.cpp`](../../src/compiler/analyzer/src/parser_component.cpp), [`react-core-coverage.md`](../reference/react-core-coverage.md)) | Move the body into one of the rows above |
| An arbitrary call or `Math.*` other than `max`/`min` in a pure expression | Rejected at lowering | Use the allowlist, a constant, a hook, or a native handler |
| Module state, globals, closures, recursion, mutation, loops, `switch` | Not representable in a pure expression or a hook body | Native handler plus developer C++, example (d) |
| An impure helper (I/O, time, randomness, a service call) | Never compiled as a helper | Native handler plus developer C++, example (d) |

## 2. Decide where the helper goes

Work down this list and take the first match:

```text
Is the value a literal or a pure combination of literals/other constants?
  -> top-level export const (compile-time constant)              example (b)
Is the work one call to an allowlisted function or method?
  -> call it directly in the expression                          example (a)
Is it a small pure function in the component's own file (no loops, switch, mutation, state)?
  -> function useX(typed params) { return <pure value>; }        example (c)
Is it shared across files?
  -> no working form yet; duplicate the useX hook per file        example (c)
     (cross-file helper modules are ADR-128 / issue #552)
Anything else (I/O, time, locale-dependent logic, loops, switch, mutation, shared mutable state)?
  -> native handler with // Note: bind::<id> plus developer C++   example (d)
```

The ordering matters. A constant costs nothing at run time and is the least surprising port edit. The
allowlist is part of the normative IR spec ([`ir-v1-expr.md`](../specs/ir-v1-expr.md) section 4.2),
so an allowlisted call is the intended spelling, not a workaround. The hook form is the workaround.
Native handlers are the escape hatch for everything the pure subset cannot say.

## 3. Worked examples

### (a) Allowlisted call

Name-based functions are imported from `"tessera"`; the string and number forms are methods on the
receiver. `Math.max`/`Math.min` map to the allowlist (`max`/`min`, or `maxOf`/`minOf` for a spread list); other `Math.*` are not available.

```tsx
import { formatNumber, toFloat } from "tessera";

export function PriceTag({ name, cents }: { name: string; cents: int }) {
  const trimmed = name.trim();
  const label = trimmed.toUpperCase();
  return (
    <View>
      <Text>{label}</Text>
      <Text>{formatNumber(toFloat(cents) / 100.0, 2)}</Text>
    </View>
  );
}
```

- `trim()` and `toUpperCase()` are the total string methods of
  [`ir-v1-expr.md`](../specs/ir-v1-expr.md) section 4.2, so they emit `tessera::ui::string_*` helpers.
- `formatNumber` is on the same allowlist. Its C++ emission is deferred today; see section 5 before
  relying on it in a generated build.
- A bare `trim(name)` is not the spelling: the string methods are method calls, so write
  `name.trim()`.

### (b) Top-level `const` imported across files

A top-level constant must be a pure expression of literals and other top-level constants; it is
evaluated at compile time and may be imported by another project file
([`jsx-subset-v1.md`](../specs/jsx-subset-v1.md) section 4).

```tsx
// src/utils/pricing.tsx
export const TAX_RATE = 0.2;
export const CURRENCY = "$";
```

```tsx
// src/ui/Price.tsx
import { CURRENCY, TAX_RATE } from "../utils/pricing";
import { toFloat } from "tessera";

export function Price({ cents }: { cents: int }) {
  const total = toFloat(cents) * (1.0 + TAX_RATE);
  return <Text>{CURRENCY + total.toFixed(2)}</Text>;
}
```

The import extension is omitted and the specifier is relative. A constant is a value, so it is
importable exactly like a component or a type. It cannot call a function, read state, or depend on
the environment; if it needs to, it is not a constant and belongs in example (a), (c) or (d).

### (c) A reusable pure helper as a `use*` custom hook

Custom hooks are compile-time inlined at each call site and are implemented today
([`custom-hooks-v1.md`](../specs/custom-hooks-v1.md),
[ADR-065](../../decisions/ADR-065-custom-hooks-by-compile-time-inlining.md),
[`hook_expansion.cpp`](../../src/compiler/analyzer/src/hook_expansion.cpp)). They must be a
`function useX(...)` declaration (an arrow is `TESSERA_REACT_HOOK_FORM`) and must be called
unconditionally at the top level of a component body. A hook with zero hook calls and only a
`return` is accepted and expands.

The form that works today declares the hook in the **same file** as the component:

```tsx
// src/ui/Price.tsx
import { toFloat } from "tessera";

function useFormatPrice(cents: int, currency: string) {
  const amount = toFloat(cents) / 100.0;
  return currency + amount.toFixed(2);
}

export function Price({ cents, currency }: { cents: int; currency: string }) {
  const price = useFormatPrice(cents, currency);
  return <Text>{price}</Text>;
}
```

The intended split — a hook in a `utils/format.tsx` imported by the component — is specified
([`custom-hooks-v1.md`](../specs/custom-hooks-v1.md) section 2, ADR-065 item 6) but **import-following
is not implemented yet**: `collect_hook_declarations` reads only the module it is given (ADR-065,
"What this does not settle"). This does not compile today, and reports `TESSERA_REACT_UNKNOWN_HOOK`:

```tsx
// src/utils/format.tsx (intended; import-following not implemented yet)
import { toFloat } from "tessera";

export function useFormatPrice(cents: int, currency: string) {
  const amount = toFloat(cents) / 100.0;
  return currency + amount.toFixed(2);
}
```

Until it lands, duplicate the hook in each file that needs it, or fold the logic into an allowlisted
call or a constant. The hook's body has the shape of a component body: hook calls, handler
declarations, pure `const` locals, and exactly one final `return`. That is why it can hold a
`const`/arithmetic but not a loop, `switch`, or mutation. The returned value can be a pure
expression, an array literal, or an object literal. The call is unconditional and at the top level,
not inside JSX, a `?:`, or an `if`.

This is a workaround: the name starts with `use` only to fit the inlining pass. The general helper
form, including cross-file modules, is ADR-128; plan to rewrite these when it lands.

### (d) Impure or complex: native handler plus developer C++

A native handler is a `const` arrow declared in the component body and preceded by
`// Note: bind::<id>` ([`jsx-subset-v1.md`](../specs/jsx-subset-v1.md) section 9.3). Its TSX body is
the designer's preview body (setter calls, `const` locals, `if`, an optional final `return`); in
production the required member `<id>(...)` of the developer class runs instead
([ADR-040](../../decisions/ADR-040-generated-base-and-developer-class.md)). The production path is
the one that can use loops, `switch`, mutation, services, or any C++ library.

```tsx
import { useState } from "tessera";

export function Price({ cents }: { cents: int }) {
  const [label, setLabel] = useState<string>("");
  // Note: bind::format_price
  const formatPrice = (): void => {
    setLabel("...");
  };
  return (
    <View>
      <Text>{label}</Text>
      <Button onClick={formatPrice}>Show price</Button>
    </View>
  );
}
```

The generated base declares `void format_price()` as a required member of the developer-owned
`Price` class; implement it in `Price.cpp` and set the label through the generated state accessor.
A missing member is a compile error (`TESSERA_CG_MISSING_BINDING`), never a silent no-op. The C++
body and the TSX preview body are kept equivalent by the developer; the preview-parity test can
compare them.

## 4. Limitations and exact diagnostics

| Diagnostic | When it fires | Fix |
|---|---|---|
| `TESSERA_IR_UNSUPPORTED` — "`name` is not a pure function of ir-v1.md section 4.2" | A call in a pure expression names anything outside the allowlist, including a same-file helper, unsupported `Math.*` (only `Math.max`/`Math.min` map), or an arbitrary method | Use an allowlisted call, or move the logic to a hook/native handler |
| `TESSERA_JSX_SUBSET_CALL` | The subset spec names this for a non-allowlisted call ([`jsx-subset-v1.md`](../specs/jsx-subset-v1.md) section 8.2); the rules pass emits it today for a malformed `.map` | Same as above for the call case; fix the `.map` shape for the list case |
| `TESSERA_REACT_HOOK_FORM` | A hook is an arrow/function expression instead of `function useX(...)` | Write a function declaration |
| `TESSERA_REACT_HOOK_ORDER` | A hook is called conditionally, inside JSX, or not at the top level | Hoist the call to the component body |
| `TESSERA_REACT_HOOK_RETURN` | The return is not a pure expression/array/object literal, or a whole object return is passed as a value | Return allowed values; bind fields (`p.field`) instead of passing `p` |
| `TESSERA_REACT_HOOK_ARG` | A hook argument's count or type does not match the declaration | Match the typed parameters |
| `TESSERA_REACT_CUSTOM_HOOK` | A hook form the spec does not accept (and the legacy rejection when the custom-hooks switch is off) | Use the accepted declaration form |
| `TESSERA_REACT_UNKNOWN_HOOK` | A `useX` call the expansion did not inline: an imported custom hook (import-following is not implemented), or a typo/unsupported hook | Declare the hook in the same file, or use a core hook/native handler |
| `TESSERA_CG_MISSING_BINDING` | A `// Note: bind::<id>` has no matching C++ member | Implement `<id>` in the developer class |
| `TESSERA_JSX_SUBSET_STATEMENT` | A statement the subset does not accept (early `return` in a component, `let`, loop, `switch` outside a handler) | Move it to a native handler |

Two codegen notes for a port that must generate C++ now:

- `formatNumber` and substituting templates are deferred in codegen even though the evaluator and
  designer accept them ([`designer.md`](../design/designer.md) section 2.1). Prefer
  `n.toFixed(2)` for a displayed value until that lands.
- `int` overflow in generated code is plain C++ arithmetic, not the evaluator's rule. Where the
  two disagree, the evaluator is the reference for the designer and the generated C++ is the
  shipping target.

## 5. Do not

- **Do not expect module state or globals.** There is no module object and no mutable top-level
  binding to share between files; only compile-time constants cross files.
- **Do not expect closures or a function value.** A helper cannot be passed around as a value; only
  the handler forms of [`jsx-subset-v1.md`](../specs/jsx-subset-v1.md) section 9 have a value
  position.
- **Do not mutate.** A pure expression has no assignment, and a hook body has no `let` or
  reassignment.
- **Do not recurse.** A hook may not call itself or form a cycle (`TESSERA_REACT_HOOK_CYCLE`), and a
  helper body has no callable form.
- **Do not call a helper from inside JSX or a condition through the hook form.** Hooks are
  unconditional top-level calls; `cond ? useX() : ...` and `{useX()}` are `TESSERA_REACT_HOOK_ORDER`.
- **Do not assume a hook imported from another file expands.** Import-following is not implemented
  yet; keep a `useX` hook in the component's file (`TESSERA_REACT_UNKNOWN_HOOK` otherwise).
- **Do not assume `Math.*` works.** Only `Math.max`/`Math.min` map to the allowlist; use the listed numeric functions for the rest.
- **Do not import from `node_modules` and expect it to run.** No npm package is compiled; a bare
  import needs a configured package root or a class-B shim (ADR-058).

## 6. See also

- [`../specs/jsx-subset-v1.md`](../specs/jsx-subset-v1.md) — module structure, expressions, handlers
- [`../specs/custom-hooks-v1.md`](../specs/custom-hooks-v1.md) — the `use*` form and its diagnostics
- [`../specs/ir-v1-expr.md`](../specs/ir-v1-expr.md) — the allowlisted pure functions (section 4.2)
- [`../reference/react-core-coverage.md`](../reference/react-core-coverage.md) — module-scope helpers
- [`../../decisions/ADR-058-react-vite-port-compatibility-tiers.md`](../../decisions/ADR-058-react-vite-port-compatibility-tiers.md)
  — the four port classes; project helper modules are deferred
- [`../../decisions/ADR-065-custom-hooks-by-compile-time-inlining.md`](../../decisions/ADR-065-custom-hooks-by-compile-time-inlining.md)
  — why the hook form works
- [`../../decisions/ADR-040-generated-base-and-developer-class.md`](../../decisions/ADR-040-generated-base-and-developer-class.md)
  — the native-handler C++ member
- [`../../decisions/ADR-128-pure-helper-modules.md`](../../decisions/ADR-128-pure-helper-modules.md)
  — the planned general helper-module form (proposed)
- Issue [#552](https://github.com/thnak/Tessera/issues/552) — project helper modules
