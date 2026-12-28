# Application framework decision register

One living entry point for app-framework decisions. [decisions/README.md](../README.md) holds the
ADR index, metadata schema and status rules; the [register index](README.md) links every
area. The generated block lists every ADR whose metadata `Area` is `app-framework`, grouped by status,
with supersede/amend links already resolved (do not chain-walk superseded decisions). The
block is maintained by `python3 -B scripts/gen_adr_index.py --write` and checked by the
`decisions` gate; never edit it by hand.

<!-- generated:register-decisions:start -->
### In force

- [ADR-030](../ADR-030-app-platform-completeness.md) — App-platform completeness: navigation, restore, shell, i18n, accessibility, data — **Accepted**.
- [ADR-033](../ADR-033-app-completeness-gap-resolutions.md) — App-completeness gap resolutions — **Accepted**.
- [ADR-042](../ADR-042-jsx-startup-surface.md) — A declarative JSX startup surface with a framework-provided loading screen — **Accepted**.
- [ADR-043](../ADR-043-launch-modes-and-state-reuse.md) — Launch modes and state reuse — **Accepted**.
- [ADR-050](../ADR-050/README.md) — Application-framework layer above the UI runtime (lifecycle, services, task scopes, app state, native render surfaces) — **Implemented** (amended by ADR-138, ADR-142).
- [ADR-052](../ADR-052-networking-platform-stacks.md) — Networking uses the platform HTTP stacks behind one `fetch`-shaped interface — **Implemented**.
- [ADR-067](../ADR-067-pending-ui-transitions-suspense-lazy.md) — Pending UI: `useResource`, `Suspense`, transitions, deferred values and `lazy` — **Implemented**.
- [ADR-075](../ADR-075-fetch-shim-and-query-layer.md) — Server data in TSX: a `fetch` shim and a query layer, both over the one net client — **Accepted**.
- [ADR-082](../ADR-082-add-on-packages-and-extension-api.md) — Add-ons: build-time extension packages, a versioned Extension API, and a runtime sandbox spike — **Accepted**.
- [ADR-105](../ADR-105-router-guards-and-query.md) — Router guards, query params and Navigate: a blocker on the controller, a query on the entry, navigate-on-mount as a component — **Implemented**.
- [ADR-106](../ADR-106-i18n-shim-namespaces-typed-keys-defaults.md) — The i18n shim gains namespaces, literal-union keys, default values and an i18next catalog import — **Implemented**.
- [ADR-107](../ADR-107-forms-bridge-react-hook-form-zod.md) — react-hook-form and zod bridge for forms — **Implemented**.
- [ADR-108](../ADR-108-typed-data-layer-runtime.md) — The typed data layer: queries, mutations and interceptors over `HttpService` and `DataStore` — **Implemented**.
- [ADR-112](../ADR-112-live-service.md) — `LiveService`: a live connection with topic observables, reconnect, polling fallback and query invalidation; an opt-in cookie jar — **Accepted**.
- [ADR-114](../ADR-114-live-hub-tsx-surface.md) — The TSX surface of the live connection (`LiveHub`), typed topics, and the style-port follow-ups of ADR-113 — **Implemented**.
- [ADR-115](../ADR-115-use-mutation.md) — `useMutation` from TSX: a keyed-invalidating write through a service method, state cells for pending and error, a provider seam over `Mutation` — **Implemented** (amended by ADR-157).
- [ADR-116](../ADR-116-router-i18n-completions.md) — Router and i18n completions: keyed blockers, typed query, unload guard, context/ordinal keys and the catalog commands — **Implemented**.
- [ADR-118](../ADR-118-persisted-state-use-storage.md) — Persisted state (`useStorage`, `useStorageJson`) and the remaining DOM substitutes — **Implemented**.
- [ADR-145](../ADR-145-startup-caches-across-launches.md) — Caches for the next launch: build-time GPU textures and glyphs, pipeline cache blobs, a decoded-image disk tier and one shared `CacheStore` policy — **Accepted**.
- [ADR-154](../ADR-154-async-status-timing-progress-hooks.md) — Loading state, elapsed time and progress are three opt-in hooks over one operation — **Accepted**.
- [ADR-158](../ADR-158-network-middleware.md) — A middleware chain around `HttpService`, shared by `send` and `submit` — **Accepted**.

### Proposed

- [ADR-129](../ADR-129-openapi-services.md) — OpenAPI to typed services at build time (no runtime spec parsing) — **Proposed**.
- [ADR-159](../ADR-159-auth-session.md) — `AuthSession` owns session state, tokens and sign-out; the app implements sign-in — **Proposed**.
<!-- generated:register-decisions:end -->

## Open questions and recorded decisions

The entries below are the `Open questions` sections of the app-framework specs and design notes,
copied from the old repo-wide register. `_resolved_` marks a recorded V1 decision;
`_DEFERRED_` marks a decision that waits on the stated trigger; `_superseded_` points at a
later ADR. Answer the question in its source document first, then update its entry here in
the same change, or record an ADR and link both places.

**[`docs/specs/i18n-v1.md`](../../docs/specs/i18n-v1.md#9-deferredopen-questions)**

- **specs/i18n-v1.md#1** — V1 sorts by code points (documented); locale collation uses ICU Collator over the pinned data when the first ordering requirement appears. _DEFERRED; ICU already pinned; no locale requirement yet_
- **specs/i18n-v1.md#2** — Catalogues are compiled into the app in V1; runtime packs are post-V1 and need the resource-lifecycle/unload path. _DEFERRED; G-16/Q-15 no runtime packs; resource-lifecycle-v1.md_
- **specs/i18n-v1.md#3** — JSON catalogues live in-tree with an extraction script; no TMS integration until the first external vendor is chosen. _DEFERRED; No vendor decision; spec marks after V1_
- **specs/i18n-v1.md#4** — Apps declare the fallback family chain in the theme; tests register deterministic fonts only; a missing glyph stays a diagnostic and never falls back to system fonts in tests. _resolved; Deterministic-golden rule + text.md font loading_

**[`docs/specs/async-data-v1.md`](../../docs/specs/async-data-v1.md#9-deferredopen-questions)**

- **specs/async-data-v1.md#1** — V1 uses hand-written typed resources and queries in C++; no query language, GraphQL, or schema codegen. Keys stay canonical JSON + hash. _resolved; async-data-v1 section 8 G-20/G-21 keeps GraphQL/streaming out; V1 scope discipline (AGENTS rule 8)._
- **specs/async-data-v1.md#2** — Cache is disposable: a version or key-scheme bump discards and refetches, no compaction. Key rotation lands with the encrypted-cache slice. _resolved; async-data-v1 sections 2/8 G-20 (disk cache optional, versioned); migration cost is not justified for refetchable data._
- **specs/async-data-v1.md#3** — Prefetch uses background priority and a bounded byte budget, and is suppressed when hidden, unfocused, or power-save; visible fetches always win the tick budget. _resolved; async.md section 5 priority order plus ADR-019; runtime-config asyncMainThreadBudgetMs._
- **specs/async-data-v1.md#4** — Already decided: streaming/subscriptions stay out of V1 (G-21, no release assigned); adding them requires a new spec for ordering and backpressure. _resolved; async-data-v1 section 8 G-21; V1 scope discipline; section 8.1 leaves streaming to services/networking._
- **specs/async-data-v1.md#5** — V1 keeps per-window caches; cross-window sharing is limited to store-event invalidation, with no shared memory cache. _resolved; async-data-v1 section 8 G-20; multi-window is post-V1 (rendering-production-plan parks it), so a shared cache has no host yet._

**[`docs/design/services/status-and-open-questions.md`](../../docs/design/services/status-and-open-questions.md#10-open-questions)**

- **design/services/status-and-open-questions.md#1** — Vendored static libcurl + mbedTLS in services/networking; platform stacks (WinHTTP, NSURLSession) only as optional implementations behind the same HttpClient interface. _resolved; dependencies.md selects libcurl+mbedTLS for services/networking; ADR-012 requires static linking, so the vendored stack is the default and no platform stack can be required._
- **design/services/status-and-open-questions.md#2** — Already decided: JSON + ICU MessageFormat source validated and compiled at build time to a generated C++/binary catalog; no runtime catalog parsing. _resolved; ADR-033 G-16/Q-15 and i18n-v1.md section 12 fix JSON+ICU compile-time catalogs with no FTL runtime._
- **design/services/status-and-open-questions.md#3** — The generator validates ui/routes.json and emits a typed RouteTable plus a compile-time screen-id enum; IR/codegen reference screens by id only and the runtime never parses route JSON. _resolved; navigation-v1 section 1 requires build-time validation and compile-time screen ids; ADR-007/ADR-036 keep generation in the compiler, not the runtime._
- **design/services/status-and-open-questions.md#4** — No framework background loop in V1: suspend cancels or checkpoints service work and restore rebuilds from the snapshot; OS background jobs are app-declared native adapters only. _resolved; mobile-integration 3.1/5 bans background GPU work; ADR-019 power-aware defaults; ADR-024 keeps any bridge at the OS edge._
- **design/services/status-and-open-questions.md#5** — SecretStore capability service in the HAL: DPAPI/Credential Manager, Keychain, Android Keystore, Linux Secret Service over D-Bus; a missing store returns Unsupported, never plaintext. _resolved; ADR-020 puts OS access behind the HAL; ADR-012 rules out statically linked LGPL libsecret; bridges.md lists storage/secrets as an OS-edge bridge._
- **design/services/app-lifecycle-rulings.md#6** — Who marks the in-frame service-lookup region: the host's frame step, not `runtime::RuntimeLoop` and not the whole tick. _resolved (AF3, issue #175); `RuntimeLoop::tick()` drains the completion queue and advances the fixed step in one call, so a whole-tick `FrameScope` would count a service's own legal `start()`/`stop()` lookup resuming from that drain. Marking only the stage after the drain is not expressible from outside the method, and splitting it to expose the seam would put an app-framework concept into layer 0 (ADR-050 section 1 rule 1). AF3 therefore places the mark at the frame step the host owns (`begin_frame` through `end_frame`), never around `RuntimeLoop::tick()`; `FrameScope` counts nesting, and lifecycle dispatch stays outside the region because `on_app_state` is not frame work. The mark itself is wired by the host slice that first has in-frame lookups to catch (AF5 codegen), since nothing resolves a service mid-frame today and a mark with no caller cannot be distinguished from a working one by a test. Documented in `docs/design/services/app-lifecycle-rulings.md` section 11.1._
- **design/background-work.md#3** — Where the timer wake source lives, and who joins it with the pacer deadline. _resolved (AF2, issue #174); ADR-050 section 5 item 2 calls timers a layer 0 wake source, so `runtime::TimerQueue` plus `RuntimeLoop::next_timer_wait_seconds()` are the seam and nothing in layer 0 names `appfw`, a service or an app state. Firing order is `(deadline, registration sequence)`, and a periodic timer that missed periods fires once and advances past `now` rather than bursting. The join itself is **not** wired into `WindowHost` yet: the driver still parks on the pacer deadline only, which is correct while no timer is scheduled, and adding the term belongs to the host slice that first schedules one (the same reasoning section 11.1 records for the in-frame mark). `app/idle_policy.hpp` is unchanged, so a host clamps whichever deadline is nearer. Documented in `docs/design/background-work.md` section 3._

**[`docs/design/startup-and-loading.md`](../../docs/design/startup-and-loading.md#11-open-questions)**

- **design/startup-and-loading.md#1** — Defaults: desktop first frame <=300 ms warm / <=1 s cold; mobile cold <=1.5 s; cached auth check <=150 ms; route shell <=100 ms; overridable per app profile. _resolved; Turns the startup-and-loading section 3 example targets into normative budgets; diagnostics budgets per ADR-022, tuned by loading-matrix.md profiles._
- **design/startup-and-loading.md#2** — Default is an app-level async session check plus route-level auth guards from routes.json, rendering shell + auth overlay; blocking gate and guest mode are opt-in. _resolved; navigation-v1 section 4 runs guards before commit; startup section 5 lists the gate modes; ADR-030 section 1 makes auth part of routing._
- **design/startup-and-loading.md#3** — No minimum display time in V1: show the first real frame as soon as it is ready and use indeterminate stage text instead of a timed floor. _resolved; startup-and-loading section 4 warns a floor makes startup feel slower and section 1 rule 6 bans fake progress._
- **design/startup-and-loading.md#4** — Preload only on explicit intent (hover/focus/press/back-stack), one in-flight preload per window, disabled under power-save, background, or low battery. _resolved; navigation-v1 G-13 makes prefetch intent-based; ADR-019 requires adaptive power-aware defaults instead of eager loading._
- **design/startup-and-loading.md#5** — Default cache-first for shell/skeleton and app-marked cacheable keys (with a stale marker), network-first for user-initiated refresh; policy is declared per key. _resolved; async-data-v1 section 8.1 defines the per-key policies; startup-and-loading section 8 requires an app-marked cacheable set with stale marking._
- **design/startup-and-loading.md#6** — Measure deterministic stage timestamps (cold/warm first frame, TTFP, TTI, resource wait) through diagnostics counters; no perceived-load sampling or user metric in V1. _resolved; ADR-022 structured metrics plus the scripted startup metrics in startup-and-loading section 10; deterministic mode pins them for tests._
- **design/startup-and-loading.md#7** — Framework runtime caches are disposable and unencrypted in the OS cache directory, evicted deterministically by LRU within a total and per-kind budget, cleared on logout, and never store `Cache-Control: no-store` or app-sensitive entries. _resolved; owner decision 2026-12-16, [ADR-145](../ADR-145-startup-caches-across-launches.md); startup-and-loading section 11; build-time GPU textures/glyphs, pipeline cache blobs and the decoded-image tier are the three cache families. App data caches remain governed by async-data-v1 G-20/Q-19 (optional encrypted disk cache)._

**[`docs/specs/state-restoration-v1.md`](../../docs/specs/state-restoration-v1.md#8-deferredopen-questions)**

- **specs/state-restoration-v1.md#1** — Deferred: V1 restores on the same device only. Trigger: a post-V1 sync/session service ships, reusing the versioned snapshot schema with a server-side merge. _DEFERRED; state-restoration section 8 scopes it out; ADR-030 makes restoration a versioned compatibility surface so later sync can reuse it._
- **specs/state-restoration-v1.md#2** — Drafts are per window and per route entry with no cross-window merge: the newest saved_at wins and the other copy is dropped with a diagnostic. _resolved; state-restoration section 5 restores per window and G-14/Q-13 prefer log-and-drop over merging unbounded state._
- **specs/state-restoration-v1.md#3** — JSON v1 with no compaction; sensitive sections use AES-GCM with a per-app key from SecretStore, and when no keystore exists drafts are simply not persisted. _resolved; G-14/Q-13 fix JSON plus size caps and allow encrypted drafts; ADR-012/keystore rule keeps keys out of the snapshot blob._
- **specs/state-restoration-v1.md#4** — Drop the modal, keep the restored parent stack and emit a diagnostic; a modal never reattaches to a different parent route or param set. _resolved; state-restoration 7.1 restores a modal only when its parent route and auth state are valid, and section 4 falls back to the route root._

**[`docs/specs/navigation-v1.md`](../../docs/specs/navigation-v1.md#11-deferredopen-questions)**

- **specs/navigation-v1.md#1** — No browser-history integration in V1: desktop back is a shortcut/OS back routed through the same back stack, and the Wasm preview keeps its own in-memory stack. _resolved; ADR-030 rejects browser-history/router runtimes; ADR-024 forbids a browser bridge in production._
- **specs/navigation-v1.md#2** — An activation targets the focused window unless it names a window or sets openIn=newWindow; cold start targets the main window; each window keeps its own stack. _resolved; deep-linking-v1 section 6 fixes openIn existing/newWindow; navigation-v1 section 8 gives each window its own stack._
- **specs/navigation-v1.md#3** — Param types are declared in ui/routes.json; the generator emits a typed params struct plus validator, and the runtime rejects malformed or unknown params before mount. _resolved; navigation-v1 section 3 requires typed params validated before mount; ADR-007 keeps generation in the compiler rather than the runtime._
- **specs/navigation-v1.md#4** — Deferred: out of V1 (one global stack; modalStack=nested is modal-local only). Trigger: a post-V1 tabbed shell needs preserved per-tab history. _DEFERRED; ADR-033 Q-11 defers per-tab stacks and navigation-v1 section 6 already defines modal-local nesting._
