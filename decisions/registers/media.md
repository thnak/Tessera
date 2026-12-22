# Media decision register

One living entry point for media decisions. [decisions/README.md](../README.md) holds the
ADR index, metadata schema and status rules; the [register index](README.md) links every
area. The generated block lists every ADR whose metadata `Area` is `media`, grouped by status,
with supersede/amend links already resolved (do not chain-walk superseded decisions). The
block is maintained by `python3 -B scripts/gen_adr_index.py --write` and checked by the
`decisions` gate; never edit it by hand.

<!-- generated:register-decisions:start -->
### In force

- [ADR-092](../ADR-092-structured-image-sources.md) — Structured image sources for `<picture>` — **Implemented**.
- [ADR-098](../ADR-098-image-load-events.md) — Deferred image load events (`Image onLoad` / `onError`) — **Implemented**.
- [ADR-099](../ADR-099-gltf-3d-viewer-and-rhi-3d-extension.md) — glTF 3D viewer and an additive RHI 3D extension — **Accepted**.
- [ADR-101](../ADR-101-raster-map-component.md) — A raster Map component over a tile-source seam, with no bundled tiles and no network in the engine — **Implemented**.
- [ADR-138](../ADR-138-media-engine.md) — Media engine: framework-owned orchestration over two levels of providers (platform media providers and fine-grained codec providers), build-time extension, open image decoders, and the pressure recovery path for optional heavy services — **Accepted** (amends ADR-050).
<!-- generated:register-decisions:end -->

## Open questions and recorded decisions

The entries below are the `Open questions` sections of the media specs and design notes,
copied from the old repo-wide register. `_resolved_` marks a recorded V1 decision;
`_DEFERRED_` marks a decision that waits on the stated trigger; `_superseded_` points at a
later ADR. Answer the question in its source document first, then update its entry here in
the same change, or record an ADR and link both places.

**[`docs/design/media-and-export.md`](../../docs/design/media-and-export.md#7-deferredopen-questions)**

- **design/media-and-export.md#1** — No DRM/protected-playback path in V1; apps route it through a platform service or custom element, never the core renderer. _DEFERRED; Deferred trigger: an app requires protected playback, forcing a vendor/platform DRM choice (Widevine/PlayReady/FairPlay) outside V1._
- **design/media-and-export.md#2** — No PDF/print library ships in V1; platform shell print APIs are the first path, a library only with dependencies and notices entries. _DEFERRED; Deferred trigger: a target app requires PDF export, which needs a license/static-link review under ADR-012/ADR-013._
- **design/media-and-export.md#3** — Vector export keeps an explicit raster fallback; no SVG fidelity contract or export API is scheduled for V1. _DEFERRED; Deferred trigger: an export API is scheduled and a deterministic golden can pin text/vector fidelity._
- **design/media-and-export.md#4** — Background playback is platform policy, not framework policy; apps pause/duck explicitly and the runtime never auto-resumes. _DEFERRED; Deferred trigger: the Android/iOS media surface lands (Big Step F), where focus/interruption rules become testable._
- **design/media-and-export.md#5** — No `tessera-media` package is planned for V1; media stays app/platform code behind the documented seams. _DEFERRED; Deferred trigger: an owner product decision after V1, with a dependency + notices entry before any package code._

**[`docs/specs/media-components-v1.md`](../../docs/specs/media-components-v1.md#10-decisions)**

- **specs/media-components-v1.md#14** — Playback rate is 1x only in the first release; another rate keeps 1x and is reported with `TESSERA_MEDIA_RATE_UNSUPPORTED` (owner, 2026-12-22). No time-stretch is planned yet. _resolved_
- **specs/media-components-v1.md#15** — The first playback round is Windows with local and progressive files and sound; Linux GStreamer and HLS/DASH are later rounds (owner, 2026-12-22). _resolved_
