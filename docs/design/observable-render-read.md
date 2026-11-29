# Reading a service observable in render (`useObservable`)

Status: implemented ([#1044](https://github.com/thnak/Tessera/issues/1044) and
[#1045](https://github.com/thnak/Tessera/issues/1045) need it). The decision is the owner-accepted
answer of [`app-framework-open-questions.md`](app-framework-open-questions.md) section 6.2 (option
(c), an explicit hook), which is ADR-050 open question 6; no new ADR, because nothing here reverses
or adds to that answer. This note records how the compiler realizes it. The normative parts live in
[`services-manifest-v1.md`](../specs/services-manifest-v1.md) (the `observables` key),
[`ir-v1.md`](../specs/ir-v1.md) (the `observables` list) and [`ir-v1-expr.md`](../specs/ir-v1-expr.md)
section 4.5 (the `obs::` reads).

```tsx
export function Header() {
  const nav = useService<Navigator>();
  const title = useObservable(nav.title);          // Observable<string>, listed in services.json
  const route = useObservable(nav.route);          // Observable<Route>, a declared record
  return <Text>{title} / {route.depth}</Text>;
}
```

## 1. Why a hook and not an implicit read

An implicit read (any mention of a manifest-listed observable) would need dependency tracking in the
compiler and would subscribe because of a read buried in a callback. The hook makes the subscription
visible in source, follows the rules of hooks (top level, never in a handler), and fixes the
subscription set at mount: no dynamic tracking, which is why signals were rejected in ADR-050
section 6. A derived value stays a C++ concern (`Computed<T>` is deferred by the same ADR).

## 2. Surface

- **Manifest.** A service lists `observables: [{ "name", "type" }]`. `type` is an IR value type (never
  `void`); a record must be declared in the module. The C++ interface exposes each as
  `tessera::appfw::Observable<T>& name()`: non-const, because subscribing registers an observer.
  A member name is unique across the observables and methods of one service.
- **TSX.** `const x = useObservable(svc.member)`: one `const` name, top level, and the argument is a
  direct member access on a `useService` binding declared above it. The value is read-only; writes
  stay service methods called from handlers or effects. A scalar is read as `x`, a record as
  `x.field`. A `list<T>` observable is a list template's source (`tags.map(...)`, #1138: the
  plan reads it through `obs_<name>_value()`), and an `optional<T>` one prints through a coalesce
  (`{note ?? "none"}`, `{owner?.name ?? "nobody"}`; a bare `a?.b` prints the zero value when
  absent, #1139). `services.d.ts` types the member as `readonly` and declares
  `useObservable<T>(source: T): T`, so an editor checks the same shape.
- **Effect and memo dependencies (#1057).** `[title]` is a plain-name dependency like state: the
  exact-list rule applies (an effect that reads the observable must list it), lowering gives the
  effect `obs::title`, and the generated dependency hash reads the live value through
  `obs_title_value()` (a record uses its generated `hash_value`). The observable's notification
  schedules the component, so `update_effects()` re-runs the effect only when the hash changed.
  A field of a record observable is a dependency too (#1228): `[current.id]` lowers to
  `obs::current.id` and hashes only `obs_current_value().id`, so the effect ignores the record's
  other fields. It is valid when the body reads `current`, and a scalar, list or optional observable
  has no fields to list. An effect whose body is setter and service calls has no native body either:
  it lowers to an inline handler, so `useEffect(() => { notes.open(id); }, [id]);` needs no `bind::`.
- **Item templates.** A read inside a `.map` item template, and inside a `VirtualList` item template
  (the item text is emitted in the component's own member function, so the service pointer is in
  reach), works and is pinned by the runtime test: every item shows the live value and re-renders on
  a change.
- **Preview.** The canvas preview has no service. A store observable is seeded with the store's
  initial record (#1102); any other observable reads the zero value of its type (the accessor's
  value before attach), so a component that renders one still builds. A host that wants real values
  puts them under the `obs::` id in the scope.
- **Lists and optionals (#1138, #1139).** A `list<T>` observable is a list template's source
  (`tags.map(...)`): the plan reads it through `obs_<name>_value()`. An `optional<T>` one prints
  through a coalesce (`{note ?? "none"}`, `{owner?.name ?? "nobody"}`); a bare `a?.b` prints the
  zero value when absent.

## 3. Pipeline

| Stage | What it does |
|---|---|
| Rules (`rules/src/observable.cpp`) | `check_observable` checks the form and declares `SymbolKind::Observable`; `check_observable_services` resolves the binding and the member against the manifest and records the type. Errors reuse `TESSERA_REACT_HOOK_FORM`, `TESSERA_REACT_HOOK_ARG` and `TESSERA_REACT_HOOK_ORDER`; the message names the members the manifest lists |
| Lowering | one `ir::Observable` (`obs::<name>`, `svc::` id, member, type); `x` and `x.field` resolve to `obs::x` and `obs::x.field` like a record-typed state |
| IR validation | `obs::` ids are declared with their type, so a dotted read is member-checked; an entry naming a service the component does not declare is `TESSERA_IR_UNRESOLVED` |
| Codegen | a cached `Observable<T>*` and a `Subscription` per entry, `attach_services()` caches the address, `mount()` subscribes, `unmount()` releases, reads go through `obs_<name>_value()` |
| Evaluator | `obs::x` is an ordinary scope entry (a record is a record value), so the differential suite feeds the same values to both sides |

## 4. Runtime behavior

- **One bit per leaf of a record, one per other observable.** A record-typed `obs::x` splits like a
  state record (ADR-056 decision 1): `obs::x.field` depends on the bit of that leaf, a whole read on
  every leaf bit (#1114). The subscription keeps the previous value and marks the leaves that differ
  (a printable scalar is compared; a list or optional leaf is marked on every notification, because the
  generated record has no equality). A non-record observable is one bit. A binding that reads another
  cell or another observable is not re-run (pinned by the runtime test, which writes `unread` 50 times
  and checks the `title` text was not touched).
- **Coalescing is the observable's.** The observable notifies once per scheduler flush however many
  `set()` calls happened (`observable.md`). The callback marks the bit and calls `schedule_update()`;
  the component's ticket runs in the same flush or the next pass. An unchanged value schedules
  nothing, so a static app stays idle.
- **Before attach.** `build()` may run before `mount(context)`; `obs_<name>_value()` then returns the
  zero value of `T`, and `mount()` without a context subscribes nothing (the pointer is null).
- **No copy.** Reads bind `const T&` to the live value. A `T` should be a value type or an immutable
  snapshot handle; the callback may not keep the reference.
- **Threads.** Writes and notifications happen on the UI thread, inside the flush, so every component
  sees one value per frame.

## 5. What this unblocks

`useParams`/`useLocation` ([#1044](https://github.com/thnak/Tessera/issues/1044)) are a read of the
route observable of the router service, and the zustand-shaped `create` hook
([#1045](https://github.com/thnak/Tessera/issues/1045)) is a store over `Observable<T>`. Both slices
(the `RouterService` and the store shim spec) are not in this tree yet, so they stay with those
issues; the compiler side they need is this note.
