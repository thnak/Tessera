# JSX/TSX subset v1

Status: proposed (Big Step C, defined in [AGENTS.md](../../AGENTS.md#big-steps-group-work-dont-micro-step)).
Decision records: [ADR-036](../../decisions/ADR-036-own-jsx-frontend-and-react-like-model.md) (own
JSX/TSX front end; React-like model) and [ADR-037](../../decisions/ADR-037-self-contained-wasm-designer.md)
(self-contained Wasm designer).

This document is the normative definition of the source language that the Tessera front end accepts.
Anything not accepted here is a compile error (section 12). It does not define what the accepted
constructs mean at run time; that is defined in [`component-model-v1.md`](component-model-v1.md) and
[`ir-v1.md`](ir-v1.md).

## 0. How to read this document

### 0.1 Terms

| Term | Meaning in this document |
|---|---|
| Front end | The Tessera lexer, parser and analyzer that turn source text into an AST and then IR ([`compiler.md`](../design/compiler.md) section 3) |
| AST | Abstract syntax tree: the parser output (section 16). It never reaches code generation |
| IR | The intermediate representation defined in [`ir-v1.md`](ir-v1.md); the only input to code generation |
| Subset | The part of JSX/TSX defined here |
| Component | A function that returns JSX and follows section 6 |
| Intrinsic | A built-in element such as `View` (section 11) |
| Pure expression | An expression with no side effects, from the grammar in section 8 |
| Setter | The second value returned by `useState`, for example `setCount` |
| Handler | A function value passed to an event prop or to an effect (section 9) |
| Native handler | A handler whose run-time behavior is developer-written C++ in the developer-owned component class, announced by a `// Note: bind::<id>` comment (section 9.3). The bind id names a required member of that class ([ADR-040](../../decisions/ADR-040-generated-base-and-developer-class.md)) |
| Preview body | The TypeScript body of a native handler; the browser designer runs it because it cannot run C++ (section 9.3) |
| Span | A source location: file, byte offset and length, and 1-based start and end line and column (section 13.2) |

The rest of the vocabulary is in the [glossary](../reference/glossary.md).

The specs this one depends on are indexed in [`docs/README.md`](../README.md). The ones a reader of
this document needs most: [`component-model-v1.md`](component-model-v1.md) (component, hook, props,
event and lifecycle semantics), [`ir-v1.md`](ir-v1.md) (the IR this document lowers to),
[`compiler.md`](../design/compiler.md) (the stages, and "Tier 1" versus "Tier 2"),
[`stylesheet-v1.md`](stylesheet-v1.md) (`style` and `className` values) and
[`custom-hooks-v1.md`](custom-hooks-v1.md) (a project-declared `use...` function).
## 1. Purpose and non-goals

Purpose: let React/TypeScript developers write UI in familiar syntax while keeping the language small
enough to parse, analyze statically, lower to IR and run in the designer without a JavaScript
engine ([ADR-036](../../decisions/ADR-036-own-jsx-frontend-and-react-like-model.md)).

Non-goals:
- Running arbitrary TypeScript or JavaScript. There is no JavaScript runtime in a production app or
  in the designer ([ADR-024](../../decisions/ADR-024-native-first-boundaries.md)).
- Type checking. Types are parsed and used to lower values to IR types (section 5); the front end
  does not implement TypeScript's type system and never reports TypeScript type errors.
- Compatibility with existing React code. Such code compiles only if it already stays inside this
  subset.

## 2. Source files

- Extensions: `.tsx` and `.jsx`. Both use the same grammar; type annotations in `.jsx` are an error
  (`TESSERA_JSX_SUBSET_TYPES`).
- Encoding: UTF-8. A leading byte order mark is ignored. Invalid UTF-8 is an error.
- Line endings: LF and CRLF are both accepted and are one line break for spans. A lone CR is an
  error.
- Files are discovered by the `include` and `exclude` globs of `tessera.json`
  ([`project-config-v1.md`](project-config-v1.md)).
- One file is parsed without reading other files. Imports are resolved after parsing (section 4).

## 3. Lexical grammar

### 3.1 Whitespace, comments, identifiers and keywords

- Whitespace: space, tab, LF, CR.
- Comments: `// ...` to end of line and `/* ... */` (not nested). Comments are kept with their spans
  because binding annotations are comments (section 9.3).
- `IDENT = [A-Za-z_$][A-Za-z0-9_$]*`. A state, prop, record field or list item named like a C++ keyword (`long`, `template`) is `TESSERA_CODEGEN_UNSUPPORTED`. Only ASCII is allowed in identifiers. Text inside strings,
  templates and JSX text may contain any Unicode.
- Reserved: `import`, `export`, `from`, `function`, `const`, `return`, `true`, `false`, `null`, `as`.
  Words that are keywords in TypeScript or JavaScript but unused here (`class`, `let`, `var`, `if`,
  `for`, `while`, `switch`, `try`, `await`, `async`, `new`, `this`, `delete`, `typeof`, `instanceof`,
  `yield`) are reserved so using one gives a specific diagnostic (section 12). `as` and `type` are contextual: in binding/value positions (`{ type = "button" }`, `type={type}`, `as T`) they are ordinary identifiers; `type` starts an alias or inline import modifier only at item start or in an import list.

### 3.2 Literals
| Literal | Accepted form | Notes |
|---|---|---|
| Number | decimal integer or decimal with fraction and optional exponent: `0`, `42`, `0.5`, `1e3` | No hex/octal/binary, no numeric separators (`1_000`), no BigInt suffix. Unary minus is an operator, not part of the literal |
| String | `"..."` or `'...'` | Escapes: `\\ \" \' \n \r \t \uXXXX \u{X...}`. A raw line break inside a string is an error |
| Template | `` `text ${expr} text` `` | Each `${}` holds a pure expression; no tagged templates |
| Boolean | `true`, `false` | |
| Null | `null` | Only as a ref initial value and in comparisons allowed by section 8 |

Not accepted: `undefined` as a literal (the identifier `undefined` is rejected), array literals
except as defined in section 8.3, object literals except as defined in section 8.3.

### 3.3 Punctuators and automatic semicolon insertion

`( ) { } [ ] < > </ /> , ; : . ... => = ? ?? ?. + - * / % == != === !== < <= > >= && || ! `` ` `` `${`.
`==` and `!=` are lexed so they can be rejected with a suggestion to use `===` and `!==`
(section 8.2). `??` and `?.` are accepted over an `optional<T>` (section 8.2). All other JavaScript
operators (`++ -- += ** & | ^ ~ << >> >>>`, comma operator) are lexed and rejected (section 12).

Automatic semicolon insertion is not supported in V1: every statement ends with `;`. A missing `;` is
reported at the end of the previous token with the suggested fix "insert `;`". This is a design choice
to keep the grammar unambiguous. The project owner decided this.

## 4. Module structure

A file is a sequence of top-level items in any order:

```ebnf
Module        = { Import | ReExport | TypeAlias | ComponentDecl | ConstDecl } ;
Import        = "import" [ "type" ] NamedImports "from" STRING ";"
              | "import" IDENT "from" STRING ";"   (* STRING must end in ".module.css" *)
              | "import" "React" "from" "\"react\"" ";"
              | "import" "*" "as" "React" "from" "\"react\"" ";"
              | "import" STRING ";" ;
NamedImports  = "{" [ ImportName { "," ImportName } [ "," ] ] "}" ;
ImportName    = [ "type" ] IDENT [ "as" IDENT ] ;
ReExport      = "export" "type" "{" [ ImportName { "," ImportName } [ "," ] ] "}"
                [ "from" STRING ] ";" ;
TypeAlias     = [ "export" ] "type" IDENT "=" TypeExpr ";" ;
ComponentDecl = [ "export" [ "default" ] ] "function" IDENT "(" [ Param ] ")" [ ":" TypeExpr ] Block
              | [ "export" ] "const" IDENT [ ":" TypeExpr ] "=" ArrowComponent ";" ;
ArrowComponent = "(" [ Param ] ")" [ ":" TypeExpr ] "=>" ( Block | JsxElement | "(" JsxElement ")" ) ;
ConstDecl     = [ "export" ] "const" IDENT [ ":" TypeExpr ] "=" PureExpr ";" ;
```

Rules:
- **Imports**: named imports, with an optional `as` rename
  (`import { CardProps as Props } from "./types";`). A default import is allowed only for a
  `*.module.css` specifier, which binds that module's class map (issue #463); every other default
  import is `TESSERA_JSX_SUBSET_IMPORT`. No namespace imports (`* as x`), `import()` only inside `lazy`, no
  `require`. `import type { T } from "./types";` binds type names only and adds no runtime import
  edge (so type-only imports do not form an import cycle). An individual specifier may carry the TypeScript 4.5 inline `type` modifier (`import { useId, type ReactNode } from "react";`): that specifier is a type-only binding with no runtime import edge or component reference, and a list whose specifiers are all `type`-only is the same type-only import as `import type { ... }`.
  - `from "tessera"` imports built-in intrinsics and hooks (for example `useState`, `View`,
    `CustomElement`). Library components such as `Field` and `Form` are not built in: importing one
    from `"tessera"` is `TESSERA_IR_UNSUPPORTED` naming `tessera-ui`. `from "react"` is accepted for hooks, `lazy` and `Suspense`, as an alias of `"tessera"`;
    `const X = lazy(() => import("./X"))` is the import `{ X } from "./X"` plus the lazy-initialization commitment, never code loading ([`pending-ui-v1.md`](pending-ui-v1.md) section 7, [ADR-121](../../decisions/ADR-121-lazy-is-lazy-init.md); other forms are `TESSERA_REACT_UNSUPPORTED_API`).
  - **`import React from "react"` and `import * as React from "react"` are accepted and ignored**
    (ADR-066 item 1): the automatic JSX runtime means the binding is never read, so a port that keeps
    the import compiles. Any other default or namespace import stays `TESSERA_JSX_SUBSET_IMPORT`.
  - `from "./X"` or `from "../X"` imports a component, type or constant exported by another source
    file of the project (extension omitted). Absolute paths are errors.
  - `from "pkg"` or `from "pkg/Sub"` resolves through a package root configured in `tessera.json`
    `packages` ([`project-config-v1.md`](project-config-v1.md)): `"pkg"` is `<root>/index` and
    `"pkg/Sub"` is `<root>/Sub`, extensions omitted like a relative import. A bare specifier with
    no package root is `TESSERA_IR_UNSUPPORTED` naming the specifier; a configured root without the
    named file is `TESSERA_IR_UNRESOLVED`. `"tessera"` and `"react"` stay built in and are never
    captured by a package root of the same name. A package entry that declares a `version` is
    checked against the root's `tessera-package.json` before compilation (`TESSERA_PACKAGE_VERSION`,
    `TESSERA_PACKAGE_MANIFEST`). The component library is imported this way: `from "tessera-ui"` and
    `from "tessera-ui/<Name>"` resolve inside the one `tessera-ui` root
    ([ADR-047](../../decisions/ADR-047-component-library-layers-and-design-language.md)). When the
    project has no `tessera-ui` entry, those specifiers resolve to the library bundled with the
    compiler (`Field`, `Form`); an unknown name or subpath is `TESSERA_IR_UNRESOLVED`. A configured
    `tessera-ui` entry replaces the bundled library with its own files.
  - **A component imported or declared in a file shadows the intrinsic element of the same name
    there** (issue #291), as in JavaScript. `import { Button } from "tessera-ui"` makes `<Button>`
    the library component; a renamed import shadows under its local name only; a file with neither
    keeps the intrinsic. Inside its own body a component's name stays the intrinsic, so a wrapper
    `function Button` can render `<Button>`.
  - A resolved package import follows the ordinary cross-file rules: the imported name must be
    declared in the target file, component names stay unique project-wide (an application component may reuse a `tessera-ui` name: it wins, and the library's compiles renamed, [`css-isolation.md`](../design/css-isolation.md#names-shared-with-tessera-ui)), import cycles apply,
    and the package file is compiled by the same analyzer, rules and lowering pipeline.
  - `import "./file.css";` (side-effect import) registers a stylesheet with the build
    ([`stylesheet-v1.md`](stylesheet-v1.md)); the path must end in `.css`. Lowering resolves it
    relative to the importing file and records it in `IrModule::stylesheets` (`id`, `path`,
    `hash`; [`ir-v1.md`](ir-v1.md) section 1). A missing or unreadable file is
    `TESSERA_IR_STYLESHEET_MISSING` at the import span. Generated code does not embed the CSS
    yet, so codegen warns `TESSERA_CG_STYLESHEET_NOT_EMBEDDED` naming the file (apply it with
    `compile_stylesheet()` or `tessera.json` `ui.styles` until embedding lands).
  - `import styles from "./Card.module.css";` (CSS module, issue #463) registers a **scoped**
    stylesheet and binds its class map to `styles`. Its class selectors, its `@keyframes` names and
    the `animation-name`/`animation` references to them in the same file are renamed to
    `<local>_<hash>`, where `<hash>` is 6 lowercase hex digits of FNV-1a 64 over the file's
    project-relative POSIX path ([`stylesheet-v1.md`](stylesheet-v1.md) section 3). The specifier
    must end in `.module.css`, and the path rules of every other import still apply. **`styles.<ident>`
    is its only allowed use**: a static member access that lowers to the scoped class name. A
    `className` that reads a CSS module either folds to one class string at compile time, or is a
    conditional (`c ? styles.a : styles.b`, also inside a template) whose every `styles.<ident>` read
    is a constant: the reads become the scoped literals and the choice stays the ordinary
    `conditional` expression (section 10.4). Anything else — a bare `styles`, or any expression the
    compiler cannot evaluate — is `TESSERA_JSX_STYLES_DYNAMIC` (the same reason `style` keys must be
    static, section 10.3). Two forms are refused earlier by the subset's own rules: `styles[k]` is
    `TESSERA_JSX_SUBSET_MEMBER` and `{...styles}` is `TESSERA_JSX_SUBSET_SPREAD`, since a more
    fundamental error is the more useful one to report. A `styles.<ident>` with no matching class in
    the file is `TESSERA_CSS_MODULE_UNKNOWN_CLASS`, naming the file and the class. `:global(.x)`
    leaves one class unrenamed; the block form `:global { ... }` is not supported. `import type`
    binds types, and a class map is a value, so `import type styles from "./Card.module.css";` stays
    `TESSERA_JSX_SUBSET_IMPORT`. A plain `import "./x.css";` keeps its global meaning.
- **Exports**: named exports, plus `export default function Name(...)` (ADR-066 item 1). The
  default-ness is dropped: the component is reachable by its own name, because the subset has no
  default-export resolution. An anonymous default export stays `TESSERA_JSX_SUBSET_IMPORT`, since a
  component with no name has no id.
- **Type re-exports**: `export type { A, B as C } [from "./X"];` re-exports type names, from another
  file or from the file's own imports. Other re-exports (`export { A }`, `export *`) are rejected. A
  re-exported name resolves like a directly declared type alias, so a props alias may be reached
  through a chain of re-exports and is lowered by the same rules as an inline alias.
- **Components** are `function` declarations (section 6), or an arrow function bound to an
  uppercase `const` (ADR-066 item 1): `const Avatar = ({ initials }: Props) => { ... };`. The arrow
  form takes the same parameter and body rules; its body may be a block or one JSX element, in
  parentheses or not. `const A: React.FC<Props>` (`FC`, `FunctionComponent`) supplies the
  parameter's annotation. Anonymous components are rejected ([`component-model-v1.md`](component-model-v1.md)
  section 8); a lowercase `const` arrow is an ordinary constant (with a full signature, a [pure helper](pure-helpers-v1.md), as is a lowercase `function`).
- **Top-level constants** (`ConstDecl`) made of literals and earlier constants of the same file are
  inlined where read; a component's own name wins. So are lists and object literals of them (not yet imports); a `const TABS: Tab[] = [{...}]` table is a list source (also under `filter`/`slice`) or a list prop.
- **Cycles**: an import cycle between files is an error (`TESSERA_JSX_SUBSET_IMPORT_CYCLE`).
- No top-level statements other than the items above.

## 5. Types

Type syntax is parsed so that source looks like TypeScript, and is used to choose IR types.

```ebnf
TypeExpr   = UnionType ;
UnionType  = PrimaryType { "|" PrimaryType } ;
PrimaryType= "number" | "boolean" | "string" | "null" | "keyof" IDENT  (* key type: string *)
           | STRING                                  (* string literal type *)
           | IDENT [ "<" TypeExpr { "," TypeExpr } ">" ]   (* alias or built-in *)
           | PrimaryType "[]"
           | "{" [ Member { ( ";" | "," ) Member } [ ";" | "," ] ] "}"
           | "(" [ ParamType { "," ParamType } ] ")" "=>" TypeExpr
           | "[" TypeExpr { "," TypeExpr } [ "," ] "]"   (* tuple; interpreted tier *) ;
Member     = IDENT [ "?" ] ":" TypeExpr ;
ParamType  = IDENT ":" TypeExpr ;
```

- **Numeric types (#1887).** The ISO C++ names `int`, `float`, `double`, `int8_t` to `int64_t`, `uint8_t` to
  `uint64_t`, aliases of `number` for `tsc`; each lowers to the IR type of the same name
  ([`ir-v1.md`](ir-v1.md) 2; `useState(-1)` is `int`, `useState(0.5)` `double`). `float` is a 32 bit C++ `float`, narrowed at stores. An explicit conversion is a call named after the target type with one numeric argument, `int32_t(x)`, `float(x)` ([`ir-v1-expr.md`](ir-v1-expr.md) 4.2). A bare `number` in a state type, prop
  type, handler parameter, return type or record member is rejected with
  `TESSERA_JSX_TYPE_NUMBER` and the suggestion to write `int` or `float`. The project owner decided this.
  **Type-hint rules:** state is typed by inference (`useState(0)`) or by a Tessera type hint
  (`useState<int>(0)`), and there is no third spelling. `useState<number>(0)` is an explicit error, not
  a fallback, so a port cannot silently pick the wrong numeric type. The error is reported on every
  surface (the preview CLIs print it to stderr as
  `file:line:col: error TESSERA_JSX_TYPE_NUMBER: ... (hint: ...)`).
- **Literal types.** A number literal without a fraction or exponent (`0`, `42`) is `int`, unless the
  expected type at that position is `float`, in which case it is `float`. A literal with a fraction or
  exponent (`0.5`, `1e3`) is `float`; it is an error where `int` is expected
  (`TESSERA_JSX_TYPE_MISMATCH`).
- **Arithmetic types.** `int` widens to `float` implicitly. `float` never narrows to `int` implicitly.
  `+ - *` and unary `-` on two `int` give `int`, otherwise `float`. `/` always gives `float`. `%` on two
  `int` gives `int`. Mixed signedness, narrowing stores, unsigned subtraction and float comparisons warn
  (`TESSERA_NUM_*`, [`compiler-diagnostics-v1.md`](compiler-diagnostics-v1.md) section 3.5); width and overflow: [`ir-v1.md`](ir-v1.md) 4.1.
- **`Children`.** The type of the prop named `children` (`type CardProps = { children: Children }`),
  imported from `"tessera"`. It is the only type of `children`, is never optional, and has no value
  expression: `{children}` is accepted only as a child of an element, once per component, not in a
  loop, and lowers to the IR `Slot` node ([`ir-v1.md`](ir-v1.md) section 3.4). A `Children` value
  cannot be stored, compared, passed to another prop or used in text.
- A union is accepted only as `T | null` or as a union of string literals (an enum). Type aliases are
  non-recursive and may refer to earlier or later aliases without cycles, including aliases imported from other files (a cycle is `TESSERA_IR_TYPE_CYCLE`). A component's props type may be an alias declared in another project file (section 4). A named string type (`type S = "a" | "b"`, `type Id = string`, a string `enum`) is accepted wherever a type is written, imported ones included: the front end substitutes it.
- `Ref<T>` is not written by developers; refs use the element type directly (`useRef<Text>(null)`, section 7). Element types are the intrinsic names of section 11.
- Issue #1884: homogeneous tuples `[T, T]` normalize to `T[]` (empty stays `TESSERA_JSX_SUBSET_TYPES`), `Record`/`Map` keys accept a string-literal union or alias, and `(typeof X)[number]` / `keyof typeof X` cover string-literal array and map/literal-object constants. ADR-140 (part 2 section 19): a heterogeneous tuple `[T1, T2]`, `unknown`, `typeof`, `Array.isArray`, a user type guard and a checked cast `as T` to a declared type/`unknown`/tuple (and structural assertions stay no-ops) are interpreted-tier dynamic features; primitive `as T` assertions remain no-ops in both tiers, and in the compiled tier each dynamic feature is a `TESSERA_TIER_DYNAMIC_*` error.
- Issue #1884: **generic type aliases and generic components** (`type Column<Row> = ...`, `function Table<Row>(...)`): `type Column<Row> = { key: keyof Row & string; render?: (row: Row) => ReactNode }` and `function Table<Row extends Record<string, int>>(...)` parse; a type-parameter constraint is accepted and recorded. An application `Column<User>` must pass one type argument per parameter (no defaults, no omitted arguments; arity is `TESSERA_JSX_SUBSET_TYPES`) and is substituted into a concrete type before lowering, so the IR is the same as if the object type were written out. A parameter may be used in member types (`keyof T` is `string`, the key of the subset's records and maps, so `keyof T & string` is `string`). Applications that recurse or nest deeper than 8 levels (256 total expansions) are refused with `TESSERA_JSX_LIMIT_DEPTH`. Cross-file generic aliases are not instantiated in V1.
- Not accepted: `any`, `never`, `object`, `Function`, intersections of non-record/non-key types (`&`), conditional or mapped types, other `keyof`/`typeof` forms, numeric enums and `interface extends` (string `enum` and plain `interface` are absorbed, see react-compat), generic interfaces and generic type applications outside the declared form, non-null `!` assertions, `satisfies`, decorators. `unknown` is accepted in the interpreted tier only (part 2 section 19).

## 6. Components

```ebnf
Param  = ( IDENT | DestructuredProps ) ":" TypeExpr ;
DestructuredProps = "{" PropBind { "," PropBind } [ "," ] "}" ;
PropBind = IDENT [ "=" PropDefault ] ;
PropDefault = Literal | "[" [ Literal { "," Literal } ] "]" | ObjectLiteral ;
Block  = "{" { Stmt } ReturnStmt "}" ;
Stmt   = StateDecl | RefDecl | AnimDecl | EffectStmt | HandlerDecl | LocalDecl ;
ReturnStmt = "return" ( JsxElement | "(" JsxElement ")" ) ";" ;
LocalDecl  = "const" IDENT [ ":" TypeExpr ] "=" PureExpr ";" ;
```

- A component has zero or one parameter: the props. The parameter is either a name
  (`props: CounterProps`, read as `props.initial`) or a destructuring with literal or flat
  literal-list defaults (`{ initial = 0 }: CounterProps`, `{ items = [] }: P`). The type annotation
  is required when the parameter exists. Rest elements (`...rest`) are rejected. A default may also
  be an object literal when the prop's type is a declared record (`{ padding = { top: 4 } }`, ADR-051);
  its values are literals, nested record literals or arrays of literals, and a computed value is a
  lowering error (`TESSERA_IR_UNSUPPORTED`, section 8.3).
- The name starts with an uppercase letter.
- The body is statements ending in `return`: one element, or a choice between elements and `null`
  by `?:`, `&&`, `if (c) return x;` or `switch` (each branch one `return`, no hook after the first).
  A choice is a component that shows one element or none, so it can be a `.map` row or a conditional
  child like any other ([`ir-v1-multi-root.md`](ir-v1-multi-root.md)). Loops, `try` and assignments are rejected.
- Statements before `return` may only be hook declarations (section 7), handler declarations
  (section 9) and `LocalDecl` constants. A `LocalDecl` is a pure expression recomputed on each
  update; it may not call hooks.
- Hooks must appear before any other statement kind that depends on them, are unconditional, and
  keep a fixed order; the checks are in section 7 and in
  [`compiler.md`](../design/compiler.md) section 4.
- Props are read-only. Writing to a prop or state variable directly is rejected; state changes use
  setters only. `key` and `ref` are not props of a component; they are element attributes
  (section 10.2).

## 7. Hooks

Hook calls are statements of these exact forms. Argument expressions are pure expressions.

| Statement | Accepted form | Notes |
|---|---|---|
| State | `const [x, setX] = useState<T>(init);` | Exactly two names. `<T>` may be omitted when `init` is a string, boolean, number or `null` literal or a prop with a declared type: an integer spelling (`0`) lowers to `int`, a decimal or exponent spelling (`0.5`, `1e3`) to `float` (see Literal types); write `<T>` to choose the other (`useState<float>(0)`). `init` must be pure |
| Ref | `const r = useRef<ElementType>(null);` | `ElementType` is an intrinsic name (section 11). The initial value must be `null` |
| Animated value | `const v = useAnimatedValue(init);` | `init` is a number literal or a pure expression of numbers. Handlers use `v.set(expr)` and `v.set(expr, { animate, duration, easing, spring, onComplete })`; the option rules, the accepted easings and the rejected forms are in [`animation.md`](../design/animation.md) section 6 and [`ir-v1.md`](ir-v1.md) section 2.1. Reading the value (`v.value` or any other member) is `TESSERA_JSX_SUBSET_ANIMATED_READ`; an animated value is passed whole as a prop or style value. The project owner decided this |
| Effect | `useEffect(() => { ... }, [dep, ...]);` | The body is a native handler body (section 9.3), unless it is made of setter, service and timer calls only (`setTimeout`/`setInterval`/`clearTimeout`, owned by the effect: [`jsx-subset-v1-jsx.md`](jsx-subset-v1-jsx.md) section 12.1, ADR-104), and so is its cleanup if it has one: then it needs no `// Note: bind::<id>` and lowers to an inline handler (#1228; `nav.open(id)` in `useEffect`, effect `handler` is a `handler::N`, and so is its `cleanup` when it returns one, #1235). Dependencies are names of props, state variables, animated values or environment values (`useMediaQuery`, `useBreakpoint`, `useTheme`, `useReducedMotion`), and `obs.field` of a `useObservable` record (the effect re-runs when that field changes; the body must read the observable); an expression is not allowed. Exact matching is enforced as in [`component-model-v1.md`](component-model-v1.md) section 2. `useLayoutEffect` has the same form, accepted with `useEffect` timing (ADR-066 item 1): there is no browser paint to order against |
| Layout effect | `useLayoutEffect(() => { ... }, [dep, ...]);` | Accepted with `useEffect` timing and rules: there is no browser paint to order against (ADR-066 item 1) |
| Reducer | `const [state, dispatch] = useReducer(reduce, initial);` | Limited form (ADR-066 item 4): `reduce` is a module-scope function `(state: S, action: A): S` where `S` is a record type and `A` a closed union of `{ type: "literal" }` objects, with one `switch (action.type)` whose cases each return a record. Lowers to one state cell and one handler per action type; `dispatch({ type: "x" })` in a handler calls that handler. Anything else is `TESSERA_REACT_REDUCER_FORM` |
| Context | `const Ctx = createContext<T>(default);` (module scope), `<Ctx.Provider value={expr}>`, `const v = useContext(Ctx);` | Static form (ADR-066 item 5): `<T>` is required unless the default is a string, boolean or number literal; a string context also takes `value="x"`; `expr` is a pure expression of the provider component's props and state; a consumer reads the nearest provider resolved at compile time, else the default, also when it is slot content or made by `.map`. A `type Nav = (href: string) => void` alias of the same file names a function type wherever one is written. A context may be imported from another project file under its own name (an `as` alias is not bound). Other forms are `TESSERA_REACT_CONTEXT_FORM`; an unresolvable provider is `TESSERA_REACT_CONTEXT_DYNAMIC`. A handler-valued context (`createContext<(href: string) => void>(null)`, or a record with handler members) resolves a declared handler identifier (or `null` for the no-op default) at compile time; the consumer calls it in a handler (`nav(href)` / `ctx.navigate(href)`), carried through the generated base by a static thunk (no `std::function`, issue #1612) |
| Id | `const id = useId();` | A stable string from the instance identity and the call ordinal (ADR-066 item 1). No arguments, one name, read-only; its purpose is an `id`/`aria-labelledby` pair |
| Pending UI | `const [isPending, startTransition] = useTransition();` `const feed = useResource(api.m, { k }, { suspend: true });` `const d = useDeferredValue(x);` | ADR-067, [`pending-ui-v1.md`](pending-ui-v1.md) sections 3, 5 and 6. `isPending` is a read-only bool (`beh::<isPending>.isPending`); `startTransition(() => setX(v))` is a handler statement, one parameterless arrow with one state-setter call, lowered to that `set` with `"transition": true` (any other form is `TESSERA_REACT_BIND_MISSING` or `TESSERA_IR_UNSUPPORTED`). `useResource` takes a method of a `useService` binding (never a URL), a pure key (a scalar or an object of scalars) and `{ suspend }` only; `feed.status`, `feed.data` and `feed.error` read it (`res::feed.*`; `error` is the failure text, `data` typed from the manifest method's scalar return), may be listed in an effect's dependencies, and the key must match the method's parameters (`TESSERA_REACT_HOOK_ARG`). `useDeferredValue` takes a `useState` name holding a bool, number or string-literal union, or a bool or number prop (any other type is `TESSERA_IR_UNSUPPORTED`); `d` is read-only |
| Memo | `const v = useMemo(() => <PureExpr>, [deps]);` | The safe form only (ADR-066 item 1, [`react-compat.md`](jsx-intrinsics-v1/react-compat.md) section 4.2): the wrapped expression becomes the local, because a pure inlined expression needs no memo. The dependency list is compared with the inferred set and a mismatch warns `TESSERA_REACT_MEMO_DEPS`, never errors; an absent list is accepted (section 4.2.1). A block body of `const` locals and one `return <PureExpr>;` is folded into that one expression (ADR-111 item 2: last local first, so a local may read an earlier one). Issue #1533 slice D extends the fold to pure control flow: an `if` guard (braced, or a bare `return a;`) folds to a conditional over the rest of the body, multiple guards chain, and an `if`/`else` whose branches each end in `return <PureExpr>;` (an `else if` chain recurses) folds to one conditional over the two branch expressions. Locals declared before an `if` are visible in both branches; a local declared inside a branch is scoped to it. Any other block body — a setter or service call as a statement, `let`/`var`/mutation, a loop (including the accumulating `let` form of section 9.2, which the fold refuses because the `reduce` it desugars to binds an accumulator parameter named like the local), `try`, `throw`, a branch that falls through without returning when the tail needs its value, a statement after the final `return` — a repeated local, a local shadowed by an inner arrow parameter, markup, or a result over 2048 nodes or the nesting limit keeps `TESSERA_REACT_UNSUPPORTED_API`; an object spread or computed key in the returned value folds and carries its base/keys into the inlined expression. An effectful call the fold carries through an expression (a setter named as a value) is refused where every other value expression is, at lowering (`TESSERA_IR_UNSUPPORTED`) |
| Callback | `const f = useCallback(() => <body>, [deps]);` | The safe form only: the wrapped arrow becomes the handler, because nothing here observes a function's identity. The body is classified like any declared handler (section 9). Its dependency list is checked like the memo's |

- Library hooks declared in the built-in hook manifest (section 7.1) are also accepted. Any other name
  starting with `use` gives `TESSERA_REACT_UNKNOWN_HOOK`. A hook that exists (core or manifest) but is not
  listed in `ui.hooks.allowed` gives `TESSERA_REACT_HOOK_NOT_ALLOWED`: an error when `ui.hooks.strict` is
  `true` (the default), a warning when it is `false`; in both cases the hook is still lowered normally
  ([`project-config-v1.md`](project-config-v1.md)); sources under a `packages` root are library code and exempt. `useService<Navigator>()` is accepted at the top level when `Navigator` is in `ui/services.json` ([`services-manifest-v1.md`](services-manifest-v1.md)); `nav.push(...)` is then a service call, allowed in handlers only. `const route = useObservable(nav.route);` reads a manifest-listed service observable in render (a record by field, `route.title`; read-only; subscribed at mount, `obs::route` in the IR), see [`observable-render-read.md`](../design/observable-render-read.md).
- A function whose name starts with `use` and that is declared in the project is a custom hook: it is
  expanded at each call site and never reaches the IR ([`custom-hooks-v1.md`](custom-hooks-v1.md)).
  A hook called inside a condition, a handler, an effect, a loop callback or a nested function is an
  error (`TESSERA_REACT_HOOK_ORDER`).
- The returned value of `useEffect` is not used. An effect may have a cleanup function, written as the
  last statement of the effect body: `return () => { ... };`. The cleanup is a second native handler:
  its binding id is the effect's bind id followed by `_cleanup` (effect `bind::sync` has
  cleanup `bind::sync_cleanup`), and the IR effect has an optional `cleanup` field holding that id
  ([`ir-v1.md`](ir-v1.md) section 2). The cleanup runs before the effect runs again and on unmount
  ([`component-model-v1.md`](component-model-v1.md) section 2). Its arrow body is its preview body
  (section 9.3). A `return` in any other position of an effect body is `TESSERA_REACT_EFFECT_RETURN`;
  an id that collides with another bind id is `TESSERA_REACT_BIND_ID`. The project owner decided this.

### 7.1 Built-in hook manifest

The **built-in hook manifest** is a JSON file shipped with the Tessera framework that lists every library
hook (a hook other than the core hooks above). The front end reads it to validate calls and to lower
them to IR; the build also generates the editor typings of section 16.2 from it. A project cannot add
entries: a hook written by an app developer is a custom hook and is expanded
([`custom-hooks-v1.md`](custom-hooks-v1.md)). The source file is
`src/compiler/analyzer/hooks-manifest.json`. The build embeds it in the front end (the native compiler
and the Wasm designer both contain it, so neither reads it from disk at run time) and installs a copy
at `share/tessera/hooks-manifest.json` for the typings generator.

```json
{
  "schemaVersion": 1,
  "hooks": [
    {
      "name": "useBreakpoint",
      "params": [],
      "returns": { "ts": "\"compact\" | \"medium\" | \"expanded\"", "ir": "string" },
      "lowering": { "kind": "environment", "provider": "breakpoint" }
    },
    {
      "name": "useThemeState",
      "params": [],
      "returns": { "ts": "[string, (id: string) => void]", "ir": "string" },
      "lowering": { "kind": "environment", "provider": "theme", "writable": true }
    }
  ]
}
```

| Field | Type | Meaning |
|---|---|---|
| `schemaVersion` | integer | `1`. Any other value makes the front end refuse to start (`TESSERA_JSX_MANIFEST_VERSION`) |
| `hooks[].name` | string | Hook name; starts with `use` followed by an uppercase letter; unique; must not equal a core hook name |
| `hooks[].params` | array | Parameters in order, each `{ "name": string, "ts": string, "ir": string }`. `ts` is a type of section 5; `ir` is an IR type of [`ir-v1.md`](ir-v1.md) section 2. V1 library hooks have no parameters |
| `hooks[].returns` | object | `ts`: the type seen by the analyzer; `ir`: the IR type of the value. For a `writable` hook, `ts` is a pair of the value and its setter |
| `hooks[].lowering` | object | How the call lowers to IR. The only kind in V1 is `environment` (below), with `provider` and optional `writable` (boolean, default `false`) |

Call form: `const name = useHook();` (a single `const` binding of the whole value, no destructuring, at the
top level of the component body). A `writable` hook uses the pair form `const [name, setName] = useHook();`
(exactly two names, as for `useState`). The same placement and ordering rules as for core hooks apply
(`TESSERA_REACT_HOOK_ORDER`). The value may be used in any pure expression, in JSX, and as an effect
dependency.

**`environment` lowering.** The call becomes an entry in the IR component field `environment`
([`ir-v1.md`](ir-v1.md) section 2): `{ "id": "env::<name>", "name": "<name>", "provider": "<provider>",
"type": "<ir type>" }`, and every use of the variable becomes a `ref` to that id. A **provider** is an
engine-owned source of a read-only value. When the provider's value changes, the engine marks every
component that reads it as updated, exactly as for a state change
([`component-model-v1.md`](component-model-v1.md) section 5). A component can write an environment
value only through the setter of a `writable` hook; the setter is used like a state setter in handlers
of section 9.2 and in `startViewTransition` update functions, and lowers to a write of `env::<name>`.
Other environment values are read-only. `useId` (section 7) is the one provider the host never pushes:
the generated base derives it from the instance identity. Any environment provider outside `theme`, `breakpoint`, `reduced_motion`, `media_query`, `id` and `context:<Ctx>` is a codegen error (`TESSERA_HOOK_PROVIDER_MISSING`, issue #1559).

V1 library hooks (the full contents of the V1 manifest):

| Hook | Returns | Value |
|---|---|---|
| `useTheme()` | `string` | The id of the active theme. The engine always provides a built-in theme with id `default` (no tokens); it is the active theme at start unless the project's theme asset (`assets.theme` in [`project-config-v1.md`](project-config-v1.md)) names another start theme ([`stylesheet-v1.md`](stylesheet-v1.md) section 9.1). Never empty. The project owner decided this |
| `useThemeState()` | `[string, (id: string) => void]` | The pair of the active theme id (the same value as `useTheme()`) and a setter. `setTheme(id)` makes `id` the active theme: the stylesheet engine re-resolves styles, as for any theme change ([`stylesheet-v1.md`](stylesheet-v1.md) section 9). Calling `setTheme` from a handler **is lowered** (#1236): it becomes a `set` on the component's writable `env::<name>`, and the generated handler forwards the request to the host, which routes it to `AppHost::set_theme` and pushes the accepted id back to every `useThemeState()` consumer. The argument is any pure string expression (a literal, a ternary, a value read from state). An id that is not a theme of the installed asset (`default` plus the asset's keys) is refused by `set_theme`: the active theme and the consumers are left unchanged. The component never writes the value itself, so with no host attached the call is a no-op |
| `useBreakpoint()` | `"compact" \| "medium" \| "expanded"` | The size class of the window width in dp (logical pixels): `compact` below 600, `medium` from 600 to 839, `expanded` from 840 upward; the same thresholds as [`responsive.md`](../design/responsive.md) section 2. Uses the window, not the display, and updates on resize, fold change and multi-window changes. **Implemented** (issue #692): the thresholds are the named constants in `include/tessera/ui/responsive/size_class.hpp`, computed from the same `MediaContext::viewport_width` the `@media` evaluator reads, so a stylesheet breakpoint and the hook cannot disagree. A change that stays inside one class schedules nothing |
| `useReducedMotion()` | `boolean` | True when `prefers-reduced-motion: reduce` matches: the `MediaContext::prefers_reduced_motion` value that `@media` and the animation runtime's clamp read, so the hook and the stylesheet cannot disagree. For a component that picks another layout or drops a decorative element; it does not replace the runtime clamp. **Implemented** (#1316, [ADR-090](../../decisions/ADR-090-no-imperative-animation-apis.md) decision 4) |

In the browser designer, the values come from the viewer environment set by `viewport.set` ([`designer-protocol-v1.md`](designer-protocol-v1.md) section 5). Adding a hook, changing a signature or a threshold is a change to this specification, the manifest, the evaluator and the code generator together.

## 8. Expressions

### 8.1 Grammar

```ebnf
PureExpr   = Cond ;
Cond       = Or [ "?" PureExpr ":" PureExpr ] ;
Or         = Coalesce { "||" Coalesce } ;
Coalesce   = And { "??" And } ;
And        = Equality { "&&" Equality } ;
Equality   = Relational { ( "===" | "!==" ) Relational } ;
Relational = Additive { ( "<" | "<=" | ">" | ">=" ) Additive } ;
Additive   = Mul { ( "+" | "-" ) Mul } ;
Mul        = Unary { ( "*" | "/" | "%" ) Unary } ;
Unary      = [ "!" | "-" | "+" ] Postfix ;
Postfix    = Primary { "." IDENT | "?." IDENT | "[" PureExpr "]" | "(" [ PureExpr { "," PureExpr } ] ")" } ;
Primary    = NUMBER | STRING | TEMPLATE | REGEX | "true" | "false" | "null"
           | IDENT | "(" PureExpr ")" | ArrayLit | ObjectLit ;
```

Operator precedence and left associativity follow JavaScript for the operators listed.

### 8.2 Mapping to IR expressions

| Source | IR expression ([`ir-v1.md`](ir-v1.md) section 4) |
|---|---|
| literal | `literal` |
| identifier (prop, state, local, loop variable, top-level constant) | `ref` |
| `a + b`, `-`, `*`, `/`, `%`, `<`, `<=`, `>`, `>=`, `&&`, `\|\|` | `binary` |
| `===`, `!==` | `binary` with `==`, `!=` (the typed IR has no implicit conversions) |
| `!a`, `-a`, `+a` | `unary` |
| `c ? a : b` | `conditional` |
| `a ?? b` over an `optional<T>` | `coalesce` (ADR-066 item 1): the optional and the fallback. The result is the optional's inner type |
| `a?.b` over an `optional<T>` | `optionalField` (ADR-066 item 1): the optional base and the field name. The result is an `optional<T>` of the field's type, absent when the base is absent |
| template literal | `template` |
| `f(args)` where `f` is on the pure-function allowlist | `call` |
| `a.b` where `a` is a props object, a record-typed state, or a loop item | `ref` with a dotted id (for example `item.id`) |
| `a[i]`, `a[i].b`, `a[i]?.b`, `a[i] ?? d` over a `list<T>` | `listIndex` (ADR-134): the element (or member) in range; outside, the zero value of its type or `d` |
| `typeof a`, `Array.isArray(a)`, a user guard call (interpreted, part 2 section 19) | `unary` (`typeof`), `call` (`isArray`), `typeGuard` |
| `a as T` to a declared type, `unknown` or a tuple (interpreted, part 2 section 19) | `checkCast`; a primitive assertion such as `as int` stays a dropped no-op |

- `==` and `!=` are rejected with the suggestion "use `===`/`!==`" (`TESSERA_JSX_SUBSET_LOOSE_EQUALITY`), except against `null` or `undefined` ([nullable values](jsx-subset-v1-nullable.md)).
- `??` and `?.` are accepted only over an `optional<T>` (ADR-066 item 1) and a list read (ADR-134): the IR has
  no null literal, so both are their own expression kinds. A plain `.` on an optional is an error outside a [guard](jsx-subset-v1-nullable.md).
- Operands must have compatible IR types; a mismatch is `TESSERA_JSX_TYPE_MISMATCH`. There is no
  implicit string/number coercion: `"a" + 1` is an error.
- The pure-function allowlist is defined in [`ir-v1.md`](ir-v1.md) section 4.2. A function is used by
  importing its name from `"tessera"` and calling it; `Math.max`/`Math.min` map to `max`/`min` (and to
  `maxOf`/`minOf` for one spread list argument `Math.max(...list)`, issue #1884); [pure helpers](pure-helpers-v1.md) are inlined first; other calls are `TESSERA_JSX_SUBSET_CALL`.
  `/pattern/.test(text)` lowers to `regexTest(pattern, text)` and is the only accepted use of a regex literal (elsewhere `TESSERA_IR_UNSUPPORTED`); the byte-wise subset is literals, `.` (not CR/LF), `^`/`$` anchors, classes with `\d \w \s`, groups, `|`, `* + ? {m,n}` (no flags, backreferences or lookaround; `TESSERA_JSX_LEX_INVALID_REGEX`). Named caps: pattern 256 bytes, 512 nodes, 1024 instructions, 64 classes, depth 32, repeat 64 and `2^20` steps; an over-cap or over-long match is false.
- Member access `a.b` is accepted only when the front end knows the record type of `a` (props type,
  type alias, loop item type); elsewhere `TESSERA_JSX_SUBSET_MEMBER`. `a[i]` reads a `list<T>` (a literal index
  is a whole number) and `record[key]` a map state (ADR-111 item 4); the declared type decides (ADR-134). `key in map` is map membership, lowering to `mapHas` (issue #1884).
- Evaluation: no side effects, no assignment, no closures, no function values except those in
  section 9. Order is left to right; `&&`, `||`, `??` and `?:` short-circuit. Integer overflow,
  division by zero and number formatting follow [`ir-v1.md`](ir-v1.md) section 4.1.

### 8.3 Array and object literals

A list-typed `useState` initial is an array literal (`useState<string[]>([])`, `useState<int[]>([1, 2])`) with literal elements, or (issue #1618) a list-valued expression evaluated once at build: a list reference, `new Set(list)` (`unique`), a spread (`listConcat`), `filter`, `slice`, `sort`, `map`, or a conditional whose two value branches are list-valued expressions (`controlled ? value : defaultValue`). Elements must match the declared type; a `list<Record>` array holds object literals or spread `recordUpdate` elements (ADR-134, ADR-066 item 3), and a `list<Record>` initial may also be a `.map(v => ({ ... }))` whose arrow returns an object literal of the element record; a dynamic, nested or scalar element is `TESSERA_IR_UNSUPPORTED`. A `list<Record>` setter also accepts an array literal whose elements are record object literals, record references or spreads of list expressions (`[...tokens.slice(0, i), { ... }, ...tokens.slice(i + 1)]`), lowered to an `array` or `listConcat`. A top-level constant list is accepted only as a string-literal array const for a `(typeof X)[number]` query (issue #1884).
A list-loop source (section 10.5) is a list reference, a constant list of one literal type, **or** a `filter`/`slice`/`sort`/`map` chain, an
array spread (`listConcat` whose first part is an allowed source), `new Set(list)` (`unique`) or
`Object.keys(m)` (`mapKeys`), `Object.values(m)` (`mapValues`) or a map-typed reference itself (`mapKeys`,
keys) of one, and a `useMemo` inlines to a local so a memoized filter lowers to
`listFilter`; anything else is rejected.

An object literal is accepted only as: the `style` attribute value (section 10.3), the `props`
attribute of `CustomElement` ([`custom-elements-v1.md`](custom-elements-v1.md)), the `initial`
attribute of library `Form` components, a `useState` initial or prop default of a declared record type
(ADR-051), and a record-typed prop of a component reference (ADR-103). Keys are identifiers or
string literals: no shorthand with a function value. A record spread `{ ...state, field: value }` (ADR-066 item 3, issue #1533) is accepted where the base is a same-type record reference and lowers to one `recordUpdate`; nesting nests updates.
Still refused: a non-record base is `TESSERA_IR_RECORD_VALUE`; a computed key in record position is the ADR-111 item 4 map form. An array spread `[...a, x, ...b]` is accepted (ADR-111 item 3) and lowers to one `listConcat`;
a spread of an array literal or outside an array is `TESSERA_JSX_SUBSET_SPREAD`, except that one spread list argument in a `Math.max(...list)`/`Math.min(...list)` call (or its bare `max`/`min` spelling) lowers to `maxOf`/`minOf` (issue #1884).

A record's field values are literals (`-5` is one), nested records, arrays of literals or records of
the member's element type, or a pure expression of the member type; a nested array is
`TESSERA_IR_UNSUPPORTED`. A non-member/repeated key or a missing required member is
`TESSERA_IR_RECORD_VALUE`; the declaration supplies field order.

## 9. Handlers

A handler is a function value given to an event prop, to `useEffect`, or to a callback prop such as
`onError`. Exactly three forms are accepted; a callback prop of the component itself may also be
forwarded as an event handler (section 9.4).

### 9.1 Setter reference

The name of a state setter: `onChange={setEmail}`. The setter receives the event's primary value (the
`value` of a text event, otherwise the whole payload) and its type must match the state type
([`jsx-intrinsics-v1`](jsx-intrinsics-v1/common-and-events.md) section 3).

### 9.2 Inline setter handler

An arrow function (a component-body `function` declaration is the same handler) whose body is a sequence of calls to setters, animated-value `.set(...)` and ref
`r.focus()` / `r.blur()` (no arguments, `r` from `useRef`; issue #226), `e.stopPropagation()` (`e` the handler's first parameter; ADR-100) and `focusFirst()` (no arguments; descends into the component's one `focus="first"` Overlay, [`elements-other.md`](jsx-intrinsics-v1/elements-other.md) section 4.2), with pure argument
expressions, separated by `;`:

```tsx
<Button onClick={() => { setCount(count + 1); setLast("increment"); }}>Increment</Button>
<Button onClick={() => setCount(count + 1)}>Increment</Button>
```

- A setter takes a value or a functional updater `setCount((c) => c + 1)`; reads in a handler are render-time values, as in React ([`state-updates-v1.md`](state-updates-v1.md)).
- Inside a `.map` template the arrow may also read the item and index (`onSelect={() => setSel(i + 1)}`, issue #1196; IR `captures`, [`ir-v1.md`](ir-v1.md) section 2.1), on a component's callback prop or on an element event (`<View onClick={() => open(n.id)}>`, #1199). Over a record item the arrow reads
  the fields it uses (`n.id`, `n.meta.id`); generated code captures and hashes only those fields, and a read of
  the whole record captures the record (#1239, field-granular capture).
- Parameters are allowed and typed by the event (section 9.4); they may be used in the arguments. A pointer handler reads its node-local `e.x`/`e.y` and divides by the width its own `onSizeChange` stored ([`common-and-events.md`](jsx-intrinsics-v1/common-and-events.md) section 3.1, issue #532).
- A statement may be guarded: `guard && setter(...)` runs the call only when the pure bool `guard`
  holds (issue #236). A key handler uses it as `(e) => e.key === "Escape" && setOpen(false)`; the
  `KeyEvent` `key` is compared with a W3C key-value string literal (`"Escape"`, `"ArrowDown"`, `" "`,
  a letter). It lowers to the IR action `guard`, and the generated code tests it with
  `tessera::ui::key_is`. A guard on a non-setter call is rejected.
- No other statements: no loops but `for (const x of <list source>) { ... }` (ADR-111 item 1: one `const` item, a list reference, a `filter`/`slice`/`sort`/`map`/spread/Set/`Object.keys`/`Object.values` derivation or a map-typed reference (keys), a body of the same statements as an `if` branch, no index; `list.forEach((x) => ...)` as a whole statement is that loop), no declarations beyond `const`, no calls other than setters, `.set`,
  `r.focus()`, `r.blur()`, `e.stopPropagation()`, `focusFirst()`, calls of the component's own callback props (section 9.4) and calls of a handler read from a static context (`nav(href)` / `ctx.navigate(href)`, issue #1612). The front end
  lowers this form to IR and generates C++ for it; no developer member is required, and the designer
  runs it exactly as the generated code would. `startViewTransition(update, options)` accepts only a
  handler of this form as `update` ([`view-transitions-v1.md`](view-transitions-v1.md) section 3.1). It lowers to the IR action `viewTransition` and the implicit `ViewTransitionHost` requirement ([ADR-151](../../decisions/ADR-151-start-view-transition-in-handlers.md)); the call is a statement (the `finished`/`skip()` handle is not yet available), the update is a parameterless non-async arrow, and the options are an object literal of literals.
- **Control flow** (ADR-066 item 2, issue #1533): `if`/`else`, `const`, an early `return;` and the loop jumps are accepted. `if (cond) { ... } else { ... }` lowers to one `if` action (`guard` = condition, two lists = branches; `else if` nests).
  `const x = <PureExpr>;` is an inlined local. A bare `return;` lowers to a `return` action wherever it stands (an `if` branch or loop body included) and ends the handler; `return <value>;` stays a preview-body return (9.3), rejected inline. `break;`/`continue;` in a loop body lower to the jump actions and bind the innermost loop; a jump outside a loop, a labeled jump, and any jump or early return in an `async` handler/effect (the step splitter owns the body) are rejected by name (section 12). `var` and mutation outside the accumulating form stay native. **`switch`, `forEach`, fields** (issue #1533): a `switch` on a name or member with literal `case`s is the `if`/`else` chain (empty cases group, each other clause ends in `break`, `return` or `continue`, `default` last; fall-through and a `break` inside an `if` are rejected). `xs.forEach((x) => ...)` over a list, set or map (values) is the `for...of`, a bare `return;` in it is `continue`. `const { a, b: c } = row;` and the loop head `for (const { a } of rows)` bind one `const` per field (no rest, default or nesting).
- **Accumulating loop** (issue #1533 follow-up). `let acc = <PureExpr>; for (const x of <list source>) { <update> }` (an optional type annotation on `acc` is kept) is the one `let` form. The body is one update to `acc`: `acc = <PureExpr>` or `acc +=`/`-=`/`*=`/`/=`/`%=` `<PureExpr>`, optionally under pure `if`/`else` branches that each update `acc`. It desugars in the parser to one `const acc = <list>.reduce((acc, x) => <fold>, <init>);` local, so the IR `listReduce`, the evaluator and the generated C++ carry the fold unchanged and later statements read `acc` like any `const`. A setter call, `break`/`continue`, two updates in one body, another assignment target, or a loop item named like `acc` is `TESSERA_JSX_SUBSET_MUTATION` with a help line naming the form; any other `let`/`var` or assignment keeps that code, and a classic `for (;;)` head, `for (let ...)` or `for...in` is `TESSERA_JSX_SUBSET_STATEMENT`. **Map entries** (issue #1533): the pair loop head is `for (const [k, v] of Object.entries(m))`, also written `of m` or `of m.entries()` (`v` may be left out; the accumulating form takes no pattern), and `Object.entries(m).map(([k, v], i?) => <expression>)` (value or render position), with `.filter(([k, v]) => ...)` steps before it or a final `.length`. All walk `Object.keys(m)` and read `v` as `m[k]` at each use, so `m` is a plain reference; an inner local or parameter may not reuse `k` or `v`. Any other use of `Object.entries` is rejected. `m.size` and `set.size` on a reference declared as a map, list or set is its count; on a record it is the field. `m.keys()`, `m.values()`, `set.values()` and `Array.from(listOrSet)` are lists.
- **Conditional call** (issue #1705): a ternary whose condition is any pure expression the guard and
  `if` forms accept and whose two arms are each a single call of the forms above — `cond ? setA(x) :
  setB(y)`, `info.phase === "running" ? train.pause() : train.resume()` — is one statement, in a block
  or concise body and inside an `if` branch, lowering to the same `if` action as the equivalent
  `if`/`else`. A `!`-negated single call `!cond && call(...)` lowers to that call with the negated
  guard. A nested ternary, a guarded call in an arm, or any other arm shape is
  `TESSERA_IR_UNSUPPORTED`; a body that needs more goes to a native handler (section 9.3) or the `if` form.

### 9.3 Native handler

A handler that runs developer-written C++ in production. It is a `const` arrow or `function` declared in
the component body and preceded on the previous line by the comment `// Note: bind::<id>`:

```tsx
// Note: bind::on_submit
const submit = (values: FormValues): void => {
  setStatus("saving");
};
...
<Form onSubmit={submit} />
```

- `<id>` is `[a-z][a-z0-9_]*`, unique in the project; duplicates and malformed ids are errors
  (`TESSERA_REACT_BIND_ID`). The id becomes the name of a required member of the developer class
  ([ADR-040](../../decisions/ADR-040-generated-base-and-developer-class.md)).
- Every parameter has a type annotation (section 5 types only). The return type annotation is
  required when the handler returns a value and may be omitted for a handler that returns nothing
  (`void`).
- In production, behavior is the developer's C++ member `<id>(...)` of the developer-owned
  `<Component>` class; a missing member is a compile error (`TESSERA_CG_MISSING_BINDING`), never a
  silent no-op. The TSX body is not translated to C++.
- The TSX body is the **preview body**: the browser designer runs it (it cannot run C++). It follows
  the rules of section 9.2, and may additionally contain `return <PureExpr>;` for a non-`void` handler.
  It is optional: an empty body is allowed, and the designer then does nothing for that event and
  reports the warning `TESSERA_REACT_NO_PREVIEW_BODY`. A body that is not setter calls plus an
  optional final `return` is `TESSERA_REACT_PREVIEW_BODY`. Both are warnings, never errors, and
  neither stops code generation. The project owner decided this.
- The compiler does not check the preview body against the C++ code; keeping them equivalent is the
  developer's responsibility. A project can compare them with the preview-parity test: a script of
  handler calls runs on the IR evaluator and on the generated component, and the state must match
  after every step ([`designer.md`](../design/designer.md) section 2, `tests/parity/`).
- The annotation may also precede a hook call to give its binding a stable id; the accepted
  positions are: before a handler declaration and before a `useEffect` statement. Any other position
  is `TESSERA_REACT_BIND_POSITION`.
- **Event parameter types.** Event names and payload types are those listed in
  [`component-model-v1.md`](component-model-v1.md) section 4 and in the element specs
  ([`text-editing-v1.md`](text-editing-v1.md), [`scroll-and-gestures-v1.md`](scroll-and-gestures-v1.md)).
  The typed event objects are declared by the framework typings generated for `"tessera"`
  (section 16.2). The payload records and which member is primary are defined in
  [`jsx-intrinsics-v1`](jsx-intrinsics-v1/common-and-events.md) section 2. An event prop given a
  function with a different parameter type is `TESSERA_JSX_TYPE_MISMATCH`.

### 9.4 Callback prop forwarding

A component may declare a function-typed prop and hand it on (issue #286). The prop type is
`() => void` or `(e: Record) => void`, where `Record` is a payload record
([`jsx-intrinsics-v1`](jsx-intrinsics-v1/common-and-events.md) section 2):

```tsx
export type ButtonProps = { onPress: () => void; children: Children };
export function Button({ onPress, children }: ButtonProps) {
  return <View role="button" tabIndex={0} onClick={onPress}>{children}</View>;
}
```

- `onClick={onPress}` with `onPress` a destructured callback prop of the same component lowers to one
  handler with a single IR `callProp` action ([`ir-v1.md`](ir-v1.md) section 6). Nothing is captured:
  the generated code calls the prop's `std::function` member, bound once by the caller, and skips an
  unset one. There is no allocation per event (`codegen_callback_forward_runtime` counts heap
  allocations over 10000 forwarded clicks and requires zero). Forwarding through components adds one
  `std::function` call per level, bounded by the nesting depth: a component reference cycle is
  `TESSERA_IR_CYCLE` (`lowering_callback_forward` covers a 12-deep chain and a cycle).
- A `() => void` prop forwards to any event, because the call ignores the payload. A payload prop
  forwards only to an event that delivers that same record; any other pairing is
  `TESSERA_IR_UNSUPPORTED` naming both records. A prop that is not a callback (or whose type is
  unknown) is `TESSERA_IR_UNSUPPORTED`; a name that is not a prop, setter or handler stays
  `TESSERA_IR_UNRESOLVED`.
- On a component reference (`<Inner onPress={onPress} />`) a `() => void`, scalar `(v: int) => void` or event-typed `(e: PointerEvent) => void` prop is handed on (#1728); an arrow on a reference needs its parameter annotated (`(v: int) => ...`, `(e: PointerEvent) => ...`, component-model-v1 section 3).
- A callback prop may also be called as a statement of an inline handler (section 9.2), after or
  between setter calls: `() => { setPressed(false); onPress(); }`,
  `(e) => { setValue(e.value); onChange(e); }`. A `() => void` prop is called with no argument. A
  payload prop is called with the handler's own parameter, the whole payload and nothing else
  (`onChange(e)`, not `onChange(e.value)`), and the parameter's record must be the prop's. Anything
  else is `TESSERA_IR_UNSUPPORTED`. The call lowers to the same `callProp` action, runs in order with
  the other statements and may carry a `guard`.

## Continued in part 2

Sections 10-19 live in [`jsx-subset-v1-jsx.md`](jsx-subset-v1-jsx.md) (10 JSX, 11 intrinsics, 12 rejected constructs, 13 diagnostics, 14 parsing, 15 limits, 16 front-end output, 17 tests, 18 open questions, 19 tiers); numbering is unchanged.
