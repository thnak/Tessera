# Services manifest v1 (`ui/services.json`)

Status: **draft**, the first slice of [#177](https://github.com/thnak/Tessera/issues/177) (the TSX half of
`useService<T>()`). It gives [ADR-050](../../decisions/ADR-050/service-provisioning.md) section 3.1 item 1
its schema; it decides nothing the ADR does not already say. Consumers: the front end (`useService<T>()`
type checking and lowering), codegen (the `ir::Component::services` entries,
[`service-injection.md`](../design/services/service-injection.md) section 11.5), the generated
`services.d.ts`, startup validation, and the Studio mock services
([ADR-055](../../decisions/ADR-055-studio-mock-services.md), [`studio-mock-services-v1.md`](studio-mock-services-v1.md)).

Terms: a **service interface** is a C++ abstract class with a `kServiceId`
([`service_id.hpp`](../../include/tessera/appfw/service_id.hpp)). The **manifest** lists the interfaces
TSX may name and, for each, the methods TSX may call. **IR type** is a type of
[`ir-v1.md`](ir-v1.md) section 3 (scalars, `optional<T>`, a declared record).

## 1. File

`ui/services.json` in the project, next to `ui/elements.json` (the pattern of
[ADR-028](../../decisions/ADR-028-custom-native-elements.md)). A project with no `useService` needs no
file. The file is a build input: the compiler reads it, never the C++ header.

```json
{
  "version": 1,
  "services": [
    {
      "id": "tessera.http",
      "name": "HttpService",
      "cpp": { "type": "tessera::appfw::HttpService", "header": "tessera/appfw/http_service.hpp" },
      "methods": [
        {
          "name": "cancel",
          "params": [{ "name": "ticket", "type": "int" }],
          "returns": "bool"
        }
      ]
    },
    {
      "id": "demo.nav",
      "name": "Navigator",
      "cpp": { "type": "demo::Navigator", "header": "demo/navigator.hpp" },
      "methods": [{ "name": "push", "params": [{ "name": "route", "type": "string" }], "returns": "void" }]
    }
  ]
}
```

## 2. Fields

| Field | Type | Rule |
|---|---|---|
| `version` | int | Must be `1`. A larger value is `TESSERA_SVC_MANIFEST_VERSION`; the file is not partly read |
| `services[].id` | string | Reverse-DNS name; the registry id is `service_id(id)` (FNV-1a, `service_id.hpp`). Unique in the file |
| `services[].name` | string | The TSX type name used as `useService<Name>()`. A TSX identifier, unique in the file |
| `services[].cpp.type` | string | The C++ spelling of the interface (`demo::Navigator`). Copied to `ir::Component::services[].type`. Must be a qualified type spelling: `ident(::ident)*` with optional leading `::`, `const`, template arguments, `*` and `&`; anything with `"`, `\`, a newline, `#`, `;`, `{` or `}` is `TESSERA_SVC_MANIFEST_SYNTAX` |
| `services[].cpp.header` | string | Include path of the declaring header. Copied to `...services[].header`. Must be a relative include path with no `..`, `"`, `\` or newline; anything else is `TESSERA_SVC_MANIFEST_SYNTAX` |
| `services[].methods[]` | array | The methods TSX may call. An omitted method is not callable from TSX |
| `methods[].name` | string | The C++ member function name; unique per service (no overloads in V1) |
| `methods[].params[]` | array | `{name, type}`, in call order. `type` is an IR type |
| `methods[].returns` | string | An IR type or `void`. A non-`void` result may be bound with `const` in a handler |
| `methods[].async` | bool | Optional, default `false`. The C++ method returns `runtime::Task<T>` and takes the run's `TaskContext` first; TSX awaits or chains it in a `useAsyncEffect` body or an `async` handler ([ADR-124](../../decisions/ADR-124-promise-style-handler-apis.md); `TESSERA_REACT_SERVICE_ASYNC` for a call that is neither awaited nor chained, or a sync method awaited) and `services.d.ts` types it `Promise<T>` (issue #1524) |
| `methods[].idempotent` | bool | Optional, default `false` ([ADR-124](../../decisions/ADR-124-promise-style-handler-apis.md) decision 12). A replaced chain run of an idempotent method (a read) is cancelled and the latest wins; a non-idempotent method is not cancelled by replacement, a second start while one is in flight is ignored, and its late result is delivered once (a stale UI write is still dropped). The analyzer reads it so a chain's policy is static. A non-boolean value is `TESSERA_SVC_MANIFEST_SYNTAX` |

`services[].observables[]` (optional, default none) lists the service-owned `Observable<T>` TSX may read in
render through `useObservable(svc.member)` (ADR-050 open question 6,
[`observable-render-read.md`](../design/observable-render-read.md)):

| Field | Type | Rule |
|---|---|---|
| `observables[].name` | string | The C++ accessor name and the TSX member; an identifier, unique across the service's observables and methods (`TESSERA_SVC_MANIFEST_DUPLICATE`) |
| `observables[].type` | string | An IR value type (never `void`, `TESSERA_SVC_MANIFEST_TYPE`); a declared record is read by field |
| `observables[].keyed` | bool | Optional, default `false`. A keyed observable is the accessor `Observable<T>& name(std::string_view key)`, read as `useObservable(svc.name("key"))` with a string-literal key (the route params of `RouterService`, [`router-shim-v1.md`](router-shim-v1.md) section 4.3). A keyed member read without a key, or a plain one with a key, is `TESSERA_REACT_HOOK_ARG`; a non-boolean value is `TESSERA_SVC_MANIFEST_SYNTAX` |

The C++ interface exposes each as `tessera::appfw::Observable<T>& name()` (non-const: subscribing
registers an observer), `T` being the C++ form of the IR type; a keyed one takes the key, `name(std::string_view)`,
and the returned observable's address must be stable for the service's life (codegen caches it at attach).
`services.d.ts` declares a keyed observable as a method, `name(key: string): T`.

Not in V1, reserved so a later version is additive: `events` and per-method `threading` notes. A reader
ignores a key it does not know only inside `cpp`; elsewhere an unknown key is
`TESSERA_SVC_MANIFEST_UNKNOWN_KEY` so a typo cannot silently drop a method.

## 3. What the compiler does with it

0. **Built-in interfaces.** `RouterService` ([`router-shim-v1.md`](router-shim-v1.md)), `LiveHub` ([`live-v1.md`](live-v1.md) section 8) and `LocaleService`
   ([`store-i18n-shims-v1.md`](store-i18n-shims-v1.md) section 4) resolve without a manifest
   entry (`builtin_services.hpp`); a manifest entry of the same name wins.
1. **`useService<Name>()`** (rules of hooks, top level of the component body) resolves `Name` against
   `services[].name`. A name not in the manifest, a concrete class, a string or a variable is
   `TESSERA_REACT_SERVICE_UNKNOWN` with the TSX location (ADR-050 section 3.1 item 2). A name the
   manifest does not list is the missing-provider case of issue #1559: the message names the hook, the
   provider and the manifest (`` `useService<Settings>` provider `Settings` is missing from
   `ui/services.json` ``), and the suggestion is the `{ "name": ..., "cpp": ..., "methods": ... }` entry
   to add.
2. **A call `svc.method(args)`** is checked against `methods[]`: an unknown method, a wrong argument count
   or an argument that does not convert to the declared IR type is a diagnostic naming the method and
   the manifest line. The call is accepted only in a handler or an effect (ADR-050 section 3.1 item 4);
   in the render body it is `TESSERA_REACT_SERVICE_CALL_IN_RENDER`. An unknown method is `TESSERA_REACT_SERVICE_METHOD`; using the service value other than as a call receiver is `TESSERA_REACT_SERVICE_VALUE`. A
   `useMutation(svc.method)` whose method the manifest does not list is the same missing-provider
   error: the message names `useMutation`, `Service.method` and `ui/services.json`, and the suggestion is
   the `methods` entry to add (issue #1559 step 3).
3. **Lowering** adds one `ir::Component::services` entry per distinct service (`id`, `name`, `type`,
   `header`, `source`) and one call action per call. Codegen reads the IR only.
4. **`services.d.ts`** is generated from the manifest: one `interface Name` per service with the listed
   methods, and the overload of `useService` for each name, so an editor type-checks the same rules.
5. **The id check.** Codegen emits `static_assert(T::kServiceId == tessera::appfw::service_id("<id>"))` in
   the generated base, so a manifest id that disagrees with the C++ interface is a compile error, not a
   runtime miss.
6. **Startup validation.** Each generated base exposes its requirements as `required_services()`; the
   composition root takes the union of the components it mounts and checks it with
   `find_missing_services` against the frozen scopes before P4, reporting every missing provider with
   the component and TSX location (`TESSERA_APPFW_SERVICE_MISSING`).

7. **`useObservable(svc.member)`** (rules of hooks, top level, after the `useService` it names) resolves the
   member against `observables[]`. A form that is not `const x = useObservable(binding.member)` is
   `TESSERA_REACT_HOOK_FORM`; an argument that is not a member of a `useService` binding, or a member the
   manifest does not list as an observable, is `TESSERA_REACT_HOOK_ARG` (the message lists the members
   the manifest does declare); a use inside a handler or before its service is
   `TESSERA_REACT_HOOK_ORDER`. Lowering adds one `ir::Component::observables` entry (`obs::<name>`), and
   codegen caches the observable at attach, subscribes at mount and releases at unmount.
8. **`services.d.ts`** types each observable as a `readonly` member and, when any service has one,
   declares `useObservable<T>(source: T): T`.

### 3.1 Result and error of an async method

An async method yields its `returns` type on success (a `void` method yields no value, so a `.then(r => ...)` or a bound `await` of it is `TESSERA_JSX_ASYNC_TYPE`). A failure reaches the chain's error route as an `AsyncError` ([ADR-124](../../decisions/ADR-124-promise-style-handler-apis.md) decision 5): `kind` is `Service` for an exception or error result of the developer's method (caught at the service boundary, never thrown through the frame loop), `Timeout` for a deadline, `Budget` when the run is refused because the scope is full; `message` is bounded to 256 bytes. `catch (e)` binds the message text. Cancellation (unmount, a replaced run of an idempotent method, a parked row) is not an error and runs no clause.

A method may also be a child of `Promise.all`, `Promise.race` or `Promise.allSettled` over a literal array of calls ([ADR-124](../../decisions/ADR-124-promise-style-handler-apis.md) slice 6, [`jsx-subset-v1-jsx.md`](jsx-subset-v1-jsx.md) section 12.3). Its `returns` types the destructured tuple member (`all`, `allSettled`) or the winner (`race`, which needs one type across the children); a `void` method is a child of an unbound `all` only. Its failure is the child's failure: `all` rejects into the error route (the text of the first failure), `race` rejects when the first child to settle failed, and `allSettled` turns it into `{ ok: false, error }` with the message bounded to 256 bytes. The join is idempotent (a replaced run is cancelled, latest wins) only when every child method is `"idempotent": true`; one non-idempotent child makes a second start ignored while the run is in flight. The loser of a `race` is cancelled through its `TaskContext`, so a service must stop on cancellation like any awaited method.

## 4. Diagnostics

| Code | When |
|---|---|
| `TESSERA_SVC_MANIFEST_SYNTAX` | not valid JSON, or a required field is missing or of the wrong JSON type, or `cpp.type`/`cpp.header` is not a spelling the emitter can copy into generated C++ |
| `TESSERA_SVC_MANIFEST_VERSION` | `version` is not `1` |
| `TESSERA_SVC_MANIFEST_DUPLICATE` | two services share an `id` or a `name`, or two methods of one service share a name |
| `TESSERA_SVC_MANIFEST_TYPE` | a param or return type is not an IR type, or names a record the module does not declare |
| `TESSERA_SVC_MANIFEST_UNKNOWN_KEY` | an unknown key outside `cpp` |

Every diagnostic carries the file, the JSON pointer of the offending value and the line and column.

## 5. Tests (target)

A reader table test (one case per diagnostic, plus a valid file and a round trip to the IR entry), a
front-end test for each rule in section 3, a `services.d.ts` golden, and the Studio mock test that
replaces `readServiceManifest() -> null` with this reader.
