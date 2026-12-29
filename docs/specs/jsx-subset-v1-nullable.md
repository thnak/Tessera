# Nullable values: guards and narrowing (TSX subset v1)

Normative. This is the rule for reading a nullable value in the compiled tier. It extends
[`jsx-subset-v1.md`](jsx-subset-v1.md) section 8.2.

A value is nullable when its IR type is `optional<T>`: a `T | null` prop or state, an omittable
record prop with no default, or an optional record member (`pet?: Pet`).

## 1. Reading a nullable value

A plain read through a nullable value (`user.name` where `user` may be null, or `user.pet.name`
where `pet` is optional) or a nullable value passed where `T` is required is a codegen error
(`TESSERA_CODEGEN_UNSUPPORTED`, "may be null"), unless a guard proves the value present. `?.` and
`??` need no guard.

## 2. Guards

Inside the guarded region the plain read is accepted and has type `T`, as in TypeScript.

| Guard | Narrows |
|---|---|
| `v && ...`, `v ? ... : ...` | the right side of `&&`, the first branch |
| `!v` | the second branch, and the right side of `\|\|` |
| `v !== null`, `v !== undefined`, `v != null` | as `v` |
| `v === null`, `v === undefined`, `v == null` | as `!v` |
| `a && b && ...`, `!(a \|\| b)` | everything each operand proves |
| `v?.member`, `v?.member === "x"` | `v`, and `v.member` when `member` is optional |
| `if (v) ...`, `if (!v) return ...;` | the branch, or the rest of the body |

A guard works in JSX children (`{user && <Text>{user.name}</Text>}`), attribute values, text,
component render bodies with an early `return`, and handler bodies.

`==` and `!=` are accepted against a `null` or `undefined` literal only, where they mean the same
as `===` and `!==`.

## 3. Truthiness and values

- A record or list is truthy when present. A nullable `string`, number or `boolean` is truthy as in
  JavaScript: present and not `""`, `0` or `false`. A falsy number renders nothing, where React
  would render `0`.
- `a && b` where `b` is a `boolean` is a boolean.
- `a && b` where `b` is a string (or a number, in a text position) is `b` when `a` is truthy and
  nothing (`""`) otherwise.
- `a \|\| b` over a nullable string or number `a`, with `b` of the same type, is `a` when truthy and
  `b` otherwise.

## 4. Where narrowing ends

A render condition narrows the node it guards, that node's children and the inline handlers on
them. A handler that several nodes run is narrowed by what all of them prove. A handler that an
effect, timer, behavior, mutation or dispatch also runs starts with nothing proven.

In a handler body narrowing is dropped where the value may have changed:

- a setter of a state drops what was proven about that state;
- a call out of the component (a callback prop, a service, `dispatch`, an `await`, `focus`, an
  environment setter) drops everything proven about state, props and environment values;
- a loop body, and a `catch` or `finally` block, start without what the loop or `try` body may
  change.

A read after that point needs a new guard.

Not narrowed in V1: `useResource` data, service observables, behavior outputs, and a value read
through a list index (`rows[0].owner`). Bind the value with `?.` and `??` there.

## 5. Lowering and generated code

Lowering writes a nullable condition as an explicit test (`!= null`, or a comparison of
`coalesce(v, zero)`) and marks each proven read with the `present` field of
[`ir-v1-expr.md`](ir-v1-expr.md) section 4. The IR evaluator needs no mark. Generated C++ reads
through `tessera::ui::present` (`tessera/ui/scene/present.hpp`), which gives the zero value of the
type for an empty optional and never dereferences one: a binding may run once between the change
that empties a value and the update that removes the guarded nodes.
