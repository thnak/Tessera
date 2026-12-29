# Pure project helpers v1

A project helper such as `formatPrice` in `utils/format.ts` is written as ordinary TypeScript and
called from components. The compiler replaces each call with the helper's body, as one expression,
before the rules run. There is no IR `call`, no generated function and no function value: `irVersion`
stays `1`. Decision: [ADR-128](../../decisions/ADR-128-pure-helper-modules.md). This applies to the
compiled tier; the interpreted tier keeps a helper as a function value
([ADR-140](../../decisions/ADR-140-tsx-interpreter-tier.md)).

## 1. Declaration

```tsx
export function formatPrice(cents: int, currency: string): string {
  const amount = toFloat(cents) / 100.0;
  return currency + amount.toFixed(2);
}

export const pluralize = (count: int, noun: string): string => (count === 1 ? noun : noun + "s");
```

- A module-scope `function` with a lowercase name, or a lowercase `const` bound to an arrow. A name
  starting with `use` is a custom hook ([custom-hooks-v1](custom-hooks-v1.md)), and a `function` whose
  body has a `switch` is a reducer; neither is a helper.
- Every parameter and the return type are written. Accepted types: the numeric types, `string`,
  `bool`, records, `T[]`, `Record<string, T>`/`Map<string, T>`, string-literal unions and `T | null`.
  `number`, `void`, function types, destructured or rest parameters and type parameters are not.
- An arrow constant that lacks a parameter type or return type, or returns `void`, stays an ordinary
  constant; calling it is `TESSERA_REACT_HELPER_FORM`.
- A helper is exported to be imported. Every declaration is checked, used or not.

## 2. Body

`const` locals, `if`/`else` and `return`, with every path ending in a `return`. A branch followed by
`else` needs braces, as in every block body of the subset. Each branch of an
`if` returns; an `else if` chain without a last `else` falls through to the statements after it. The
body folds to one expression: a `const` is substituted at its uses and an `if` becomes a
conditional. A branch that does not return, `let`, loops, `switch`, `try` and markup are
`TESSERA_REACT_HELPER_FORM`.

## 3. Purity

A body reads its parameters, its locals and the top-level constants of its own file, and calls
allowlisted pure functions ([ir-v1-expr section 4.2](ir-v1-expr.md)), numeric conversions, pure
methods and other helpers. An arrow is allowed only as the argument of a method (`filter`, `map`,
`reduce`). Everything else is `TESSERA_REACT_HELPER_IMPURE` or `TESSERA_REACT_HELPER_CALL`: a hook, a
service, props or state, an imported constant, a browser global, an assignment, a mutating method
(`push`, `splice`, `set`, `delete`, ...), or a statement whose value is unused. Logic that needs them
belongs in a `// Note: bind::<id>` handler of the developer class
([jsx-subset-v1 section 9.3](jsx-subset-v1.md)).

A constant is inlined with the helper, so it works from an importing file. A field of a constant
object (`PRICES.usd`) inlines that field.

## 4. Calls

A helper is called, with exactly its parameters, anywhere a pure expression is accepted: render
expressions, `const` locals, setter and service arguments, effects, reducers, custom hooks of the
same file and other helpers. It is not a value (`items.map(format)` is rejected: write
`items.map((x) => format(x))`), a call whose result is dropped is rejected, and a module constant
cannot call one (all `TESSERA_REACT_HELPER_CALL`). A prop, local, state or callback parameter of the
same name shadows the helper. A callback parameter in a helper body that would capture an argument
of the same name is renamed.

## 5. Types at the boundary

The declared types keep their meaning after inlining, as a real function call would:

- A number passed to a parameter, or returned, converts to the declared numeric type
  (`half(n)` with `half(x: float)` divides as floating point; an `int` body returned as `float`
  divides as integers first). An integer literal in a floating position becomes a floating literal.
- A floating value for an integer type, a non-number for a number, or a mismatched `string`/`bool`
  is `TESSERA_REACT_HELPER_CALL`.
- Records, lists, optionals and type aliases imported from another file are not checked here; a
  mismatch surfaces where the expression is used.

## 6. Limits

| Limit | Value | Diagnostic |
|---|---|---|
| Helpers calling helpers | 8 deep | `TESSERA_REACT_HELPER_SIZE` |
| Recursion, direct or mutual | rejected | `TESSERA_REACT_HELPER_RECURSION` |
| One call after inlining | 512 expression nodes, 128 deep | `TESSERA_REACT_HELPER_SIZE` |
| All calls of one component | 4096 expression nodes; warning from 1024 | `TESSERA_REACT_HELPER_SIZE` |

The size of an expansion is computed before it is built, so a body that repeats its argument cannot
run the compiler out of memory.

The node limits come from a measurement (2026-12-29, Linux, GCC `-O2`, the generated translation unit
of one component holding N `Text` elements):

| Source | N | Generated header | Object code | C++ compile |
|---|---|---|---|---|
| No helper (`n.toFixed(0)`) | 100 | 167 KB | 158 KB | 11 s |
| A price formatter, about 12 nodes a call | 100 | 192 KB | 235 KB | 15 s |
| The same | 200 | 380 KB | 462 KB | 30 s |
| A five-branch status text, about 50 nodes a call | 100 | 337 KB | 630 KB | 82 s |

The front end itself stayed under 0.2 s. The cost that grows is the C++ compile, faster than linearly
for branch-heavy helpers, so the cap stops one component near the last row. Bind a repeated result to
a `const` rather than calling twice.

## 7. Across files

A helper is found in the same file, or imported by name (`as` renames it) from a relative path or a
package of `tessera.json`. A helper module may be `.tsx` or `.ts` and may import helpers from a third.
Default and namespace imports and re-exports are not followed. An import cycle is the lowering's
`import cycle between project files` error, as for components. `tessera_codegen` follows imports when the project has a salt or
packages; otherwise name both files on the command line.

A diagnostic in a helper is reported in its own file. After inlining, an expression from the same
file keeps the helper's position with the call as the related span; one from another file takes the
position of the call.

## 8. Diagnostics

| Code | When |
|---|---|
| `TESSERA_REACT_HELPER_FORM` | The declaration or body is not in the form of sections 1 and 2 |
| `TESSERA_REACT_HELPER_IMPURE` | The body does something section 3 forbids |
| `TESSERA_REACT_HELPER_CALL` | A wrong argument count or type, a helper used as a value or for effect, or an unknown call in a body |
| `TESSERA_REACT_HELPER_RECURSION` | A helper reaches itself |
| `TESSERA_REACT_HELPER_SIZE` | A limit of section 6 |
