# `tessera.json` — project configuration schema v1

Status: draft for Big Step C (compiler vertical slice, defined in
[AGENTS.md](../../AGENTS.md#big-steps-group-work-dont-micro-step), section "Big Steps"). Decision:
[ADR-014](../../decisions/ADR-014-project-config-format.md) (project config format). "V1" means the
first-release scope ([AGENTS.md](../../AGENTS.md#non-negotiables) rule 8). Terms such as binding,
generated base, RHI, and golden are in the [glossary](../reference/glossary.md).
File: `tessera.json` at the project root; JSON is the source of truth, the C++ API `tessera::AppConfig` mirrors it.

## Top-level

| Field | Type | Required | Default | Notes |
|---|---|---|---|---|
| `$schema` | string | no | — | Editor schema URL |
| `schemaVersion` | integer | yes | — | Must be `3` |
| `app` | object | yes | — | Application identity and targets |
| `window` | object | no | see the `window` section | Initial window |
| `ui` | object | yes | — | Component discovery and hooks |
| `packages` | array | no | `[]` | Bare import specifiers resolved to package roots |
| `codegen` | object | no | see the `codegen` section | Generated C++ options |
| `assets` | object | no | empty | Fonts, images, theme |
| `build` | object | no | see the `build` section | CMake and toolchain |
| `dev` | object | no | see the `dev` section | Browser preview (design-time viewer, see [`designer.md`](../design/designer.md)) |
| `runtime` | object | no | see [runtime-config-v1.md](runtime-config-v1.md) | Loop, FPS, vsync/VRR, dirty rendering, resize, async |
| `loading` | object | no | see [resource-lifecycle-v1.md](resource-lifecycle-v1.md) | Startup/loading/auth/route and lazy/preload/unload policy |
| `deepLinks` | object | no | see [deep-linking-v1.md](deep-linking-v1.md) | External URL/file/command-line activation |
| `navigation` | object | no | see [navigation-v1.md](navigation-v1.md) | Route table, back stack, restore policy |
| `restore` | object | no | see [state-restoration-v1.md](state-restoration-v1.md) | Versioned route/window/scroll/draft restore |
| `i18n` | object | no | see [i18n-v1.md](i18n-v1.md) | Locales, catalogs, fallback, pseudo-locale |
| `updates` | object | no | see [updates-and-distribution-v1.md](updates-and-distribution-v1.md) | Signed update channel/manifest/apply policy |
| `buffers` | object | no | see [buffer-config-v1.md](buffer-config-v1.md) | Engine buffer/cache/queue defaults |
| `tunables` | array | no | `[]` | Explicit allowlist of user-adjustable settings |
| `diagnostics` | object | no | see [diagnostics-config-v1.md](diagnostics-config-v1.md) | Logging, tracing, profiling, crash |
| `dependencies` | object | no | empty | Include/link additions |
| `compiler` | object | no | see [compiler-config-v1.md](compiler-config-v1.md) | Optimize stage: `optimize` and per-pass `passes` switches |
| `config` | object | no | absent | Declared run-time config keys and project values, [config-v1.md](config-v1.md) section 5 |
| `net` | object | no | absent | `allowCleartext` (default `false`), `baseUrls` (what a TSX `fetch` URL may start with, [query-v1.md](query-v1.md) section 5) and `overrides` (`file`, project-relative; `enabled`, default `true`), [host-override-v1.md](host-override-v1.md); emitted as `<module>_net.hpp` |
| `permissions` | array | no | `[]` | see [permissions-v1.md](permissions-v1.md) | The permissions the app may request; nothing is on by default |

Unknown fields are **errors** (strict schema). Paths are relative to the project root; absolute paths are rejected.

## `app`

| Field | Type | Required | Default | Notes |
|---|---|---|---|---|
| `name` | string | yes | — | `^[a-z][a-z0-9-]*$` |
| `version` | string | yes | — | SemVer |
| `entry` | string | yes | — | Must exist and end in `.tsx`/`.jsx` |
| `namespace` | string | yes | — | C++ namespace root, `^[a-z][a-z0-9_]*$` |
| `targets` | string[] | yes | — | Subset of `windows`, `linux`; `macos` (ADR-010, [macOS via MoltenVK, deferred](../../decisions/ADR-010-macos-via-moltenvk-deferred.md)) and `android` are not accepted in V1 (both are Big Step F items in [AGENTS.md](../../AGENTS.md#big-steps-group-work-dont-micro-step)). The same ids name the build-time image decode-capability rows behind `tessera_codegen --target` (#1359) |
| `renderer` | string | yes | — | `vulkan` in V1 |
| `displayName` | string | title-cased `name` | Free text shown to people; [app-identity-v1.md](app-identity-v1.md) ([ADR-130](../../decisions/ADR-130-app-identity.md)) |
| `icon` | string or object | default mark | SVG master path, or `{ svg, raster }`; platform icons are generated from it |
| `id` | string | `com.example.<namespace>` | Reverse-DNS application id; the default warns |
| `publisher` | string | empty | Company or author shown by the OS and stores |
| `description` | string | empty | One line |
| `categories` | string[] | `["Utility"]` | 1 to 3 of the freedesktop main categories |

## `window`

| Field | Type | Default | Notes |
|---|---|---|---|
| `title` | string | app name | Window title; absent, the app name shown is `app.displayName` ([app-identity-v1.md](app-identity-v1.md)) |
| `width` | integer | `1280` | > 0 |
| `height` | integer | `800` | > 0 |
| `scale` | string | `auto` | `auto` or a number (DPI scale) |
| `appearance` | string | `auto` | Light/dark system chrome: `auto`, `light` or `dark`; `auto` derives from `--window-background` ([`window-chrome-v1.md`](window-chrome-v1.md)) |
| `titleBar` | string | `system` | `system` or `custom`. `custom` draws the framework `WindowChrome`; Windows only in V1, other platforms warn and keep the system chrome ([`window-chrome-v1.md`](window-chrome-v1.md)) |
| `resizable` | boolean | `true` | |

## `ui`

| Field | Type | Required | Default | Notes |
|---|---|---|---|---|
| `sourceDirs` | string[] | yes | — | Directories containing components |
| `include` | string[] | no | `["**/*.tsx", "**/*.jsx"]` | Glob patterns |
| `exclude` | string[] | no | `["**/*.test.*", "**/node_modules/**"]` | Glob patterns |
| `hooks.allowed` | string[] | when `ui.hooks` is present | no restriction | Hook names the project may call: the V1 core hooks, shim/service hooks, and the built-in manifest's environment and behavior hooks ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 7, [`behavior-hooks-v1.md`](behavior-hooks-v1.md) section 3). Empty allows none. When `ui.hooks` (and therefore this key) is absent the project is unrestricted, so older configs keep compiling. An entry that names no hook simply matches nothing. The list governs the project's own sources; files under a `packages` root are library code and are exempt, so importing a component does not require listing the hooks its implementation calls |
| `hooks.strict` | boolean | no | `true` | Severity of `TESSERA_REACT_HOOK_NOT_ALLOWED` for a known hook missing from `hooks.allowed`: error when `true`, warning when `false`. A hook name that is neither a core hook nor in the manifest is always an error (`TESSERA_REACT_UNKNOWN_HOOK`); a project-declared `use...` function is a custom hook and is expanded ([`custom-hooks-v1.md`](custom-hooks-v1.md)) |
| `limits.maxFileBytes` | integer | no | `1048576` | Front-end limit: largest source file, in bytes; greater than 0, at most `16777216` ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 15) |
| `limits.maxTokens` | integer | no | `200000` | Front-end limit: tokens per file; greater than 0, at most `4194304` |
| `limits.maxNestingDepth` | integer | no | `128` | Front-end limit: nesting of parentheses, JSX elements and expressions; greater than 0, at most `4096` (the parser recurses per level, so an unbounded value would let a project overflow the stack) |
| `limits.maxDiagnostics` | integer | no | `100` | Front-end limit: diagnostics reported per file; greater than 0, at most `10000` |
| `limits.maxComponents` | integer | no | `64` | Front-end limit: components per file; greater than 0, at most `1024` |
| `styles` | string[] | no | `[]` | CSS files, relative to `tessera.json`, safe `.css` paths, at most 16, 256 KiB each and 1 MiB in all. Applied in order after the built-in default sheet, so author rules win ties. The headless harness loads them for an `--app` run (errors `StyleInvalid`, `StyleUnreadable`, `StyleTooLarge`, exit 2) |
| `bindings.annotation` | string | no | `// Note: bind::` | Marker prefix for bindings (stable ids naming a required member of the developer class, [ADR-040](../../decisions/ADR-040-generated-base-and-developer-class.md)) |
| `bindings.manifest` | string | no | `generated/bindings.json` | Must stay inside `codegen.outDir` |

`tessera_codegen` reads the five `limits.*` keys and, under `ui.cost`, `largeRecordBytes` (default `256`) and `largeRecordFields` (default `24`): the limits of `TESSERA_IR_LARGE_RECORD` and `TESSERA_IR_LARGE_PROP_BY_VALUE` ([`compiler-diagnostics-v1.md`](compiler-diagnostics-v1.md) section 3.2), estimated bytes and flattened fields of a record, where 0 turns that check off. An unknown key, a non-integer, a value of 0 or less (a negative value for `ui.cost`) or a value above the key's ceiling in the table above fails the run (exit 1). The ceiling is part of the trust boundary ([`../design/security.md`](../design/security.md) section 2): `maxNestingDepth` in particular bounds the parser's recursion, so a project cannot ask the compiler to overflow its stack. `maxFileBytes` may exceed its 1 MiB default, up to its ceiling. In-memory paths keep the defaults.

## `packages`

Bare specifiers resolved by the compiler ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 4); empty by default. `"tessera"` and `"react"` are never captured by a package root.

| Field | Type | Required | Notes |
|---|---|---|---|
| `name` | string | yes | Bare specifier, no `/` or `.`; unique; not `tessera` or `react` |
| `root` | string | yes | Project-relative POSIX directory; no leading `./`, no `..`, no absolute path |
| `version` | string | no | The version the application requires: `X.Y.Z` (exactly that version) or `^X.Y.Z` (same major, at least `X.Y.Z`). No pre-release or build suffix, no leading zeros. Absent means no version check |

```json
"packages": [{ "name": "tessera-ui", "root": "packages/tessera-ui", "version": "^1.2.0" }]
```

Both `"tessera-ui"` and a subpath such as `"tessera-ui/primitives"` resolve inside the one root
(`<root>/index` and `<root>/primitives`).

A declared `version` is checked against the package root's `tessera-package.json` before any file is compiled; the manifest, the check and its diagnostics are in
[`package-manifest-v1.md`](package-manifest-v1.md).

## `codegen`

| Field | Type | Default | Notes |
|---|---|---|---|
| `outDir` | string | `generated` | Must not overlap `ui.sourceDirs` |
| `includeDir` | string | `generated/include` | Public generated headers |
| `namespace` | string | `<app.namespace>::gen` | Generated C++ namespace; `ident(::ident)*` only (it is written verbatim as `namespace <name> {`, so anything else is rejected) |
| `language` | string | `c++23` | `c++23` only in V1 |
| `format` | string | `clang-format` | `clang-format` or `none` (debug only) |
| `deterministic` | boolean | `true` | Must be `true` outside debug |
| `headerSuffix` | string | `.g.hpp` | Generated base header suffix (ADR-040); there is no source suffix, the base is header-only |

## `assets`

| Field | Type | Default | Notes |
|---|---|---|---|
| `fonts` | string[] | `[]` | Committed font files (OFL = SIL Open Font License, FTL = FreeType License; licenses preserved) |
| `images` | string[] | `[]` | Directories or files of PNG, JPEG, WebP and [Lottie](components/Lottie.md) (`*.lottie.json`) assets. Each file's asset name is its project-relative POSIX path and must be normalized: `/` is the only separator, no empty, `.` or `..` segments and no trailing `/`, and only `A-Z a-z 0-9 . _ - + @ ~ ( ) [ ]` plus `/` — so export names such as `Britain-25-(1).webp`, `photo@2x.png` and `scan[final].png` are valid, while space, `,` and `:` are not (`,` separates `srcSet` candidates and `:` reads as a scheme or drive letter). A refused name is reported with the offending character or segment. This is the normative statement of the asset-name charset; `asset_bundle.hpp` (`normalize_asset_name`), codegen and the generators mirror it (#1727) |
| `imageMaxFileBytes` | integer | 16777216 | Maximum size of one image file ([`resources.md`](../design/resources.md) section 2.1) |
| `imageMaxDimension` | integer | 8192 | Maximum image width or height in pixels |
| `imageMaxDecodedBytes` | integer | 67108864 | Maximum decoded size, width x height x 4 |
| `theme` | string | `null` | Path to the theme asset ([`stylesheet-v1.md`](stylesheet-v1.md) section 9.1). `null` leaves only the built-in theme `default`; pin it with `assets.themePins` (theme id to a version pin, [`theme-versions-v1.md`](theme-versions-v1.md)). `assets.fontPack` (a path to a `font-pack.json`, or an array) opts into checking the theme's `fontPacks` pins against that pack (section 5 of the same spec) |

## `build`

| Field | Type | Default | Notes |
|---|---|---|---|
| `system` | string | `cmake` | `cmake` in V1 |
| `generator` | string | `ninja` | `ninja` or a Visual Studio generator |
| `preset` | string | `dev` | Name from `CMakePresets.json` |
| `staticRuntime` | boolean | `true` | Must be `true` ([ADR-012](../../decisions/ADR-012-static-linking.md), static linking) |
| `compilerCache` | string | `auto` | `auto`, `ccache`, `sccache`, `off` |
| `sanitizers` | string[] | `[]` | Subset of `address`, `undefined`, `thread` |

## `dev`

| Field | Type | Default | Notes |
|---|---|---|---|
| `preview.backend` | string | `webgpu` | `webgpu` only in V1 |
| `preview.port` | integer | `5173` | |
| `preview.hotReload` | boolean | `true` | |

## `runtime`

See [runtime-config-v1.md](runtime-config-v1.md). Key defaults:

| Field | Default | Notes |
|---|---|---|
| `fixedTimestepHz` | `60` | Simulation tick rate (fixed-step updates per second, [`game-loop.md`](../design/game-loop.md)); deterministic |
| `maxFps` | `0` | `0` = uncapped (display/vsync limits) |
| `vsync` | `on` | `off`, `on`, `adaptive`, `mailbox` (presentation synchronization modes) |
| `dynamicRefreshRate` | `auto` | VRR (variable refresh rate) when available, safe fallback |
| `framePacing` | `auto` | `auto`, `smooth`, `low-latency`, `power-save` |
| `dirtyRendering` | `auto` | Dirty style/layout/paint/render + damage |
| `renderOnDemand` | `true` | Render only on wake/dirty events; static UI idles |
| `powerPolicy` | `adaptive` | Power/quality preset; see [runtime-config-v1.md](runtime-config-v1.md) |
| `adaptiveQuality` | `true` | Reduce optional cost on missed budgets |
| `pauseWhenOccluded` | `true` | No GPU work when hidden/minimized |
| `resizeMode` | `adaptive` | `live`, `deferred`, `adaptive` |
| `asyncWorkerThreads` | `0` | `0` = auto |
| `asyncMainThreadBudgetMs` | `2.0` | Per-tick completion budget |
| `gpuFramesInFlight` | `2` | `1..3` |
| `deterministic` | `false` | Forced by golden/headless runs |

## `loading`

Startup/loading/auth and resource policy. See
[`startup-and-loading.md`](../design/startup-and-loading.md),
[`resource-lifecycle-v1.md`](resource-lifecycle-v1.md), and
[`loading-matrix.md`](../guides/loading-matrix.md).

```json
"loading": {
  "criticalResources": ["theme.default", "font.inter.regular"],
  "brand": { "logo": "assets/images/logo.png", "background": "--window-background" },
  "authMode": "blocking",
  "restoreRoute": true,
  "resourcePolicy": "lazy",
  "preload": ["route.home"],
  "memoryBudgetMb": 256,
  "diskCacheMb": 512,
  "unloadOnBackground": true,
  "evictOnMemoryPressure": true
}
```

| Field | Type | Default | Notes |
|---|---|---|---|
| `criticalResources` | string[] | `[]` | Minimal eager set for first meaningful frame |
| `screen` | string | `skeleton` | Deprecated ([startup-api-v1.md](startup-api-v1.md) section 7.2); while read: `none`, `shell`, `skeleton`, `progress`, `spinner` |
| `brand.logo` | string | `null` | Image used by the default loading screen instead of the framework mark; must be listed by `assets.images` |
| `brand.background` | string | `--window-background` | Default-screen fill: a plain colour or a `--token` name from the theme asset |
| `authMode` | string | `blocking` | `blocking`, `overlay`, `deferred`, `background` |
| `restoreRoute` | boolean | `true` | Restore last route/deep link after auth |
| `resourcePolicy` | string | `lazy` | `lazy` (default); explicit preload list |
| `preload` | string[] | `[]` | Route/resource ids to preload on intent/idle |
| `memoryBudgetMb` | integer | `256` | Runtime resource cache budget |
| `diskCacheMb` | integer | `512` | Disk cache budget; `0` disables |
| `unloadOnBackground` | boolean | `true` | Release resources when backgrounded |
| `evictOnMemoryPressure` | boolean | `true` | Evict idle/evictable resources on pressure |

Rules: `criticalResources` stays small; `preload` is bounded/cancellable; user settings may
adjust budgets only within hard caps; golden/deterministic mode pins the critical set and load
order and ignores network/system fonts. `screen` is deprecated in favour of the JSX loading surface
and reports `TESSERA_STARTUP_CONFIG_DEPRECATED` when used; `brand.logo` must be covered by
`assets.images` and `brand.background` is a plain colour or an existing theme token
(`TESSERA_STARTUP_BRAND` otherwise).

The TSX startup declaration ([`startup-api-v1.md`](startup-api-v1.md) section 7) owns which
resources the app declares (with a priority) and which loading subtree replaces the framework
default; this block owns policy and budgets. Precedence is CLI > `AppConfig` > compiled startup
declaration > `tessera.json` > defaults; a direct overlap reports
`TESSERA_STARTUP_CONFIG_SHADOWED`.

Restore precedence: `restore.enabled` is the master switch. `navigation.restore` controls the
route stack; `loading.restoreRoute` only resumes a pending deep-link/activation after auth.
A false master disables both.

## `deepLinks`

External URL/file/command-line activation. See
[`deep-linking-v1.md`](deep-linking-v1.md) and [`guides/deep-linking.md`](../guides/deep-linking.md).

```json
"deepLinks": {
  "schemes": ["myapp"],
  "hosts": ["app.example.com"],
  "routes": [
    { "pattern": "/orders/:id", "route": "orders.detail", "auth": true },
    { "pattern": "/share", "route": "share", "auth": false, "confirm": true }
  ],
  "fileTypes": ["myapp"],
  "singleInstance": true,
  "openIn": "existing",
  "allowColdStart": true,
  "fallbackUrl": "https://app.example.com",
  "maxUrlLength": 4096
}
```

| Field | Type | Default | Notes |
|---|---|---|---|
| `schemes` | string[] | `[]` | Custom schemes; lowercase, no spaces |
| `hosts` | string[] | `[]` | HTTPS hosts for Android App Links / iOS Universal Links; no wildcards |
| `routes` | Route[] | `[]` | `pattern`, `route`, `auth`, `confirm` |
| `fileTypes` | string[] | `[]` | Extensions/UTIs (Apple Uniform Type Identifiers)/MIME types |
| `singleInstance` | boolean | `true` | Forward to existing process |
| `openIn` | string | `existing` | `existing` or `newWindow` |
| `allowColdStart` | boolean | `true` | Allow launch via link |
| `fallbackUrl` | string | — | HTTPS web fallback |
| `maxUrlLength` | integer | `4096` | Reject oversized input |

## `navigation`

```json
"navigation": {
  "routesFile": "ui/routes.json",
  "notFound": "not_found",
  "restore": true,
  "modalStack": "global"
}
```

| Field | Type | Default | Notes |
|---|---|---|---|
| `routesFile` | string | `ui/routes.json` | Static route table; path inside project |
| `notFound` | string | `not_found` | Route id for unknown paths |
| `restore` | boolean | `true` | Restore route stack on launch; requires `restore.enabled` |
| `modalStack` | string | `global` | `global` (modals share the one global stack) or `nested` (navigation inside a modal gets its own modal-local stack; not per-tab stacks, which are not in V1) |

See [`navigation-v1.md`](navigation-v1.md) for route/guard/back/deep-link semantics.

## `restore`

```json
"restore": {
  "enabled": true,
  "maxBytes": 262144,
  "persistRouteState": true,
  "persistScroll": true,
  "persistDrafts": true,
  "persistSecure": false
}
```

| Field | Type | Default | Notes |
|---|---|---|---|
| `enabled` | boolean | `true` | Master switch; disables navigation/route continuation too |
| `maxBytes` | integer | `262144` | Per-window snapshot cap |
| `persistRouteState` | boolean | `true` | Opt-in per route still applies |
| `persistScroll` | boolean | `true` | Keyed by route/list id |
| `persistDrafts` | boolean | `true` | Secure fields excluded |
| `persistSecure` | boolean | `false` | Must remain false for secure fields |

See [`state-restoration-v1.md`](state-restoration-v1.md).

## `i18n`

```json
"i18n": {
  "defaultLocale": "en-US",
  "locales": ["en-US", "vi-VN", "ja-JP"],
  "fallbackLocale": "en-US",
  "catalogDir": "locales",
  "pseudoLocale": "en-XA",
  "timezone": "platform"
}
```

| Field | Type | Default | Notes |
|---|---|---|---|
| `defaultLocale` | string | `en-US` | BCP-47 (IETF language tag); must be in `locales` |
| `locales` | string[] | `[defaultLocale]` | Packaged catalogs; every entry must be a non-empty locale tag, and no two may fold together (`en-US`/`en_us`). `tessera_codegen` emits them as the `SupportedLocale` table of `<module>_locales.hpp` ([i18n-v1.md](i18n-v1.md) 8.1, issue #1234) |
| `fallbackLocale` | string | `defaultLocale` | Deterministic fallback; emitted as `kFallbackLocale` |
| `catalogDir` | string | `locales` | Project-relative; no traversal. `<catalogDir>/<defaultLocale>.json` is the catalog `tessera_codegen` checks `t("key")` against ([store-i18n-shims-v1.md](store-i18n-shims-v1.md) 4.2) |
| `pseudoLocale` | string | `en-XA` | Test-only pseudo-localization |
| `timezone` | string | `platform` | `platform`, `UTC`, or an IANA time zone id |

See [`i18n-v1.md`](i18n-v1.md).

## `updates`

```json
"updates": {
  "enabled": true, "channel": "stable",
  "source": "https://updates.example.com/app", "publicKey": "ed25519:<64 hex>",
  "checkOnStart": true, "autoDownload": true, "autoApply": "onRestart"
}
```

| Field | Type | Default | Notes |
|---|---|---|---|
| `enabled` | boolean | `false` | Off unless explicitly enabled |
| `channel` | string | `stable` | `stable`, `beta`, `nightly` |
| `manifestUrl` | string | — | Earlier name of `source`; set only one of the two |
| `source` | string | — | HTTPS URL, network share or local folder of release folders |
| `publicKey` | string | — | `ed25519:<64 hex>`, the pinned root key |
| `keySequence` | integer | `0` | Key rotations `publicKey` already includes |
| `checkOnStart` | boolean | `true` | Background check, never blocks startup |
| `autoDownload` | boolean | `true` | Resumable/background |
| `autoApply` | string | `onRestart` | `onRestart`, `prompt`, `manual`: how the app offers an approved update. None of them skips consent |
| `applyWithoutAsking` | boolean | `false` | The only opt-in to apply at the next launch without asking |

See [`updates-and-distribution-v1.md`](updates-and-distribution-v1.md).

## `buffers`

Developer defaults for engine buffers. See
[buffer-config-v1.md](buffer-config-v1.md). Existing runtime fields
(`layerCacheBudgetMb`, `drawListCacheBudgetMb`, `asyncQueueCapacity`, `gpuFramesInFlight`)
remain under `runtime`; do not duplicate them here.

```json
"buffers": {
  "renderer": {
    "frameArenaBytes": 8388608,
    "vertexInitialVertices": 4096,
    "vertexMaxVertices": 262144,
    "stagingRingBytes": 16777216,
    "glyphAtlasBytes": 33554432,
    "textureCacheBytes": 134217728
  },
  "input": { "queueCapacity": 2048 },
  "ui": { "virtualListPoolCap": 256, "virtualListOverscanPx": 200 },
  "budgetBytes": 536870912
}
```

Rules: values are defaults, not user settings; sizes are aligned/rounded by the engine; total
budgets must not exceed `budgetBytes`; zero disables only the caches that
[`buffer-config-v1.md`](buffer-config-v1.md) documents as optional.

## `tunables`

Explicit allowlist of values users may change. See
[buffer-config-v1.md](buffer-config-v1.md) and
[`guides/tunables.md`](../guides/tunables.md).

```json
"tunables": [
  {
    "id": "renderer.stagingRingBytes",
    "type": "bytes",
    "labelKey": "settings.upload_buffer",
    "descriptionKey": "settings.upload_buffer.description",
    "min": 4194304,
    "max": 134217728,
    "step": 4194304,
    "scope": "restartRenderer",
    "category": "graphics",
    "powerImpact": "low"
  }
]
```

Rules: `id` must resolve to a real buffer/runtime value; `min <= default <= max`; `step > 0`;
`max` must not exceed the engine hard cap; `scope` is `live`, `nextFrame`,
`restartRenderer`, or `restartApp`; only listed ids are user-tunable.

## `diagnostics`

See [diagnostics-config-v1.md](diagnostics-config-v1.md). Key defaults:

| Field | Default | Notes |
|---|---|---|
| `level` | `info` | `trace`/`debug`/`info`/`warn`/`error`/`fatal` |
| `sinks` | `["debugger","ring"]` | File/console/ETW (Event Tracing for Windows)/Perfetto optional |
| `tracing` | `false` | Span tracing; file/Perfetto/Tracy sinks |
| `gpuTimestamps` | `false` | Requires backend support |
| `overlay` | `false` | Dev overlay |
| `validation` | `auto` | On in debug |
| `crashDumps` | `true` | Bounded, redacted |
| `telemetry` | `false` | Opt-in only |

## `dependencies`

| Field | Type | Default | Notes |
|---|---|---|---|
| `includeDirs` | string[] | `[]` | Added to the generated CMake target |
| `linkLibraries` | string[] | `[]` | Must be permissive and static-linkable ([ADR-012](../../decisions/ADR-012-static-linking.md), [ADR-013](../../decisions/ADR-013-project-license-mit.md)). |
| `modules` | string[] | `[]` | Opt-in framework modules; closed set, today `sqlite` (`tessera_appfw_storage_sqlite`, CMake `TESSERA_APPFW_SQLITE`, [storage-sqlite](../design/storage-sqlite.md)). The codegen loader validates it; the build option still turns the module on |
| `licenseReview` | boolean | `true` | Must be `true`; `tessera doctor` checks notices |

## Validation rules

1. `schemaVersion` must be `3` (`1` and `2` are refused with a migration hint).
2. `app.entry` must exist and be a component file.
3. `app.renderer` must be `vulkan` in V1.
4. `ui.hooks` must be an object with an `allowed` array of non-empty strings and an optional boolean `strict`; unknown keys are errors. Each known hook call the list omits is `TESSERA_REACT_HOOK_NOT_ALLOWED` (issue #1559).
5. `bindings.manifest` must be under `codegen.outDir`.
6. `codegen.outDir` must not be inside `ui.sourceDirs`.
7. `build.staticRuntime` must be `true`.
8. `dependencies` unknown keys, a non-project-relative `includeDirs` entry, an unknown `modules` id and `licenseReview: false` are errors; `dependencies.linkLibraries` must be reviewed (ADR-013, MIT license and permissive dependencies); no GPL/LGPL in statically linked code.
9. Unknown fields, absolute paths, duplicate binding ids and duplicate `packages` names and a `packages[].version` that is not `X.Y.Z` or `^X.Y.Z` are errors; a `packages[].root` is a project-relative directory inside the project.
10. `tessera generate --check` fails if generated output differs from the working tree.
11. `runtime` follows [runtime-config-v1.md](runtime-config-v1.md) validation; `deterministic` is forced for golden/headless runs.
12. `diagnostics` follows [diagnostics-config-v1.md](diagnostics-config-v1.md) validation; telemetry is opt-in and overlay is not a release default.
13. `buffers` follows [buffer-config-v1.md](buffer-config-v1.md): no duplicate values already owned by `runtime`, budgets are respected, and sizes are within engine hard caps.
14. `tunables` ids must resolve to a real buffer/runtime value; `min <= default <= max`,
    `step > 0`, and `max` is within the engine hard cap.
15. User settings are stored outside `tessera.json`; they may override only exposed tunable
    ids and never rewrite the project file. Deterministic/golden mode ignores user tunables.
16. `loading` follows [resource-lifecycle-v1.md](resource-lifecycle-v1.md): `criticalResources`
    is a small explicit set, `preload` is bounded/cancellable, and unload/eviction are enabled
    by the `unloadOnBackground` and `evictOnMemoryPressure` fields. Deterministic mode pins the critical set and load order.
    The compiled startup declaration ([`startup-api-v1.md`](startup-api-v1.md)) contributes its
    `critical` entries to the same set and adds no policy fields.
17. `deepLinks` follows [deep-linking-v1.md](deep-linking-v1.md): schemes/hosts/routes are
    unique allowlists, route patterns resolve to real routes, `fallbackUrl` is HTTPS, and no
    secrets/tokens are allowed in URLs.
18. `navigation` follows [navigation-v1.md](navigation-v1.md): routes are unique, `notFound` resolves, and `modalStack` is `global` or `nested`.
19. `restore` follows [state-restoration-v1.md](state-restoration-v1.md): size is bounded,
    secure fields are never persisted, and unknown versions fall back safely. Precedence:
    `restore.enabled` > `navigation.restore` > `loading.restoreRoute`.
20. `i18n` follows [i18n-v1.md](i18n-v1.md): locales are valid BCP-47, catalogs exist, fallback is deterministic, and catalogs are compiled/validated at build time.
21. `updates` follows [updates-and-distribution-v1.md](updates-and-distribution-v1.md): HTTPS
    manifest/allowlist, signature key present, channel known, and devtools/updates are
    release-disabled by default.
22. `window.appearance` is `auto`, `light` or `dark`; the reserved chrome tokens listed in
    [window-chrome-v1.md](window-chrome-v1.md) section 3 must be plain opaque colours.
23. `window.titleBar` is `system` or `custom`. `custom` requires the platform support of
    [window-chrome-v1.md](window-chrome-v1.md) section 8.1; on other platforms it is a runtime
    warning (`TESSERA_CHROME_UNSUPPORTED`), not a build failure, so one project source stays
    portable.
24. `loading.brand.logo` is covered by `assets.images`; `loading.brand.background` is a plain colour
    or an existing theme token; a route id used by a `Resources.*` declaration resolves in the
    navigation table ([navigation-v1.md](navigation-v1.md)).
25. `app.displayName`, `icon`, `id`, `publisher`, `description` and `categories` follow [app-identity-v1.md](app-identity-v1.md): named `TESSERA_APP_*` diagnostics for a bad id, a missing or non-square icon file and an unknown member of `app`. The optional `package` table follows [packaging-v1.md](packaging-v1.md) section 3.

## Example

```json
{
  "$schema": "https://tessera.dev/schema/project-v1.json",
  "schemaVersion": 3,
  "app": {
    "name": "factory-dashboard",
    "version": "0.1.0",
    "entry": "ui/App.tsx",
    "namespace": "factory",
    "targets": ["windows", "linux"],
    "renderer": "vulkan"
  },
  "window": { "title": "Factory Dashboard", "width": 1440, "height": 900 },
  "ui": {
    "sourceDirs": ["ui"],
    "include": ["**/*.tsx"],
    "hooks": {
      "allowed": ["useState", "useEffect", "useRef", "useAnimatedValue"],
      "strict": true
    },
    "bindings": { "annotation": "// Note: bind::", "manifest": "generated/bindings.json" }
  },
  "codegen": {
    "outDir": "generated",
    "includeDir": "generated/include",
    "namespace": "factory::gen",
    "language": "c++23",
    "format": "clang-format",
    "deterministic": true
  },
  "assets": {
    "fonts": ["assets/fonts/Inter-Regular.ttf"],
    "images": ["assets/images"],
    "theme": "assets/theme.json"
  },
  "build": {
    "system": "cmake",
    "generator": "ninja",
    "preset": "dev",
    "staticRuntime": true,
    "compilerCache": "auto",
    "sanitizers": []
  },
  "dev": { "preview": { "backend": "webgpu", "port": 5173, "hotReload": true } },
  "runtime": {
    "fixedTimestepHz": 60,
    "maxFps": 0,
    "vsync": "on",
    "dynamicRefreshRate": "auto",
    "dirtyRendering": "auto",
    "renderOnDemand": true,
    "powerPolicy": "adaptive",
    "resizeMode": "adaptive",
    "asyncWorkerThreads": 0,
    "asyncMainThreadBudgetMs": 2.0,
    "gpuFramesInFlight": 2
  },
  "loading": {
    "criticalResources": ["theme.default", "font.inter.regular"],
    "screen": "skeleton",
    "authMode": "blocking",
    "restoreRoute": true,
    "resourcePolicy": "lazy",
    "preload": ["route.home"],
    "memoryBudgetMb": 256,
    "diskCacheMb": 512,
    "unloadOnBackground": true,
    "evictOnMemoryPressure": true
  },
  "deepLinks": {
    "schemes": ["factory"],
    "hosts": ["app.example.com"],
    "routes": [
      { "pattern": "/orders/:id", "route": "orders.detail", "auth": true },
      { "pattern": "/share", "route": "share", "auth": false, "confirm": true }
    ],
    "fileTypes": ["factory"],
    "singleInstance": true,
    "openIn": "existing",
    "allowColdStart": true,
    "fallbackUrl": "https://app.example.com"
  },
  "buffers": {
    "renderer": { "stagingRingBytes": 16777216, "glyphAtlasBytes": 33554432 },
    "ui": { "virtualListPoolCap": 256, "virtualListOverscanPx": 200 },
    "budgetBytes": 536870912
  },
  "tunables": [
    {
      "id": "renderer.stagingRingBytes",
      "type": "bytes",
      "labelKey": "settings.upload_buffer",
      "min": 4194304,
      "max": 134217728,
      "step": 4194304,
      "scope": "restartRenderer",
      "category": "graphics",
      "powerImpact": "low"
    }
  ],
  "diagnostics": {
    "level": "info",
    "sinks": ["debugger", "ring"],
    "tracing": false,
    "overlay": false,
    "crashDumps": true,
    "telemetry": false
  },
  "dependencies": { "includeDirs": [], "linkLibraries": [], "licenseReview": true }
}
```

## Versioning

- Adding optional fields (for example `packages`, or the app identity fields of [app-identity-v1.md](app-identity-v1.md)): schema version stays as it is.
- Changing meaning/default of an existing field: bump the version and provide `tessera migrate` (not built yet). Version 2 (2026-12-07): `runtime.frameTarget` defaults to `hybrid`; migrating a version-1 file means changing the number, and `"frameTarget": "off"` under `runtime` keeps the old default. Version 3 (2026-12-18): `ui.hooks.allowed` is required only when `ui.hooks` is present and an absent `ui.hooks` is unrestricted; migrating a version-2 file means changing the number, since version 2 already refused a `ui.hooks` block without `allowed`.
- Removing a field: bump and provide a migration.
