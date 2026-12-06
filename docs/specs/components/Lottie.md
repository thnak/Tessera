# Lottie

A component spec in the [template](_template.md) format (ADR-064 item 4). A Lottie plays a
[Bodymovin/Lottie](https://lottie.github.io/) JSON animation inside a box: a decorative vector
animation or an illustration that moves. It is one of the stage-5 media components of
[component-library.md](../../design/component-library.md) section 8 and is **not** one of the 28
foundational components of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3; its stage number (5) is not ADR-064's tier 5, which is the collections tier. Section 9
records that nothing exists, section 10 records the decoder and scope questions the owner has not
answered.

```text
component: Lottie
family: Content
tier: 5
status: draft
implementation: none
verified_by: []
```

The template's family list has no Media family, so `Content` (the family Icon uses) is the nearest
one; the decoder is a new dependency decision (section 9). `tier: 5` names the component-library
stage, not ADR-064 tier 5; both points are open in section 10.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `src`, `label`, `playing`, `defaultPlaying`, `loop`, `speed`, `segmentStart`, `segmentEnd`, `marker`, `fit`, `onComplete`, `onError` | section 3 |
| Playback | Advances on the fixed-step clock; paused, finished and reduced-motion states hold one frame | FR3 to FR6 |
| Render-on-demand | A paused, off-screen, hidden or unmounted player requests no frame, no raster and no present | FR7, PR3 |
| Reduced motion | Shows one static frame and never advances by itself | FR8, ORD1 |
| Accessibility | Named `img` or decorative `aria-hidden`; no autoplay by default; a long loop needs a pause path | AR1 to AR6 |
| Theming | One target (`lottie`); the frames are authored, so a theme sizes and clips, never recolours | AV1 |
| Compatibility | A prop name, a closed value or a part name is never removed in a minor release | section 10 |
| Dependency | Needs a Lottie decoder; none is accepted yet and the ThorVG-off build has no backend | section 9 |

## 2. Intent and ownership

A Lottie shows an animation that a designer authored elsewhere and shipped as data, not as code. It
is not an AnimatedIcon (SVG SMIL converted at build time, part of the icon path), not an Image (a
still raster), and not a Video (decoded media with audio and a media service).

- **Owns:** its playback state and clock advance, the frame it displays, the decode and raster
  budget it asks for, its fit mapping, and its name/decoration contract.
- **Does not own:** the animation content (the authoring tool and the asset import), the decoder
  (a rendering-seam backend and a dependency decision), whether the page plays motion (the app's
  policy and the OS preference), the box size and placement (the parent layout and CSS).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `src` | embedded asset name of a `.json` Lottie document | required | The animation to play | Compile error when missing |
| `label` | text | `""` | Accessible name; empty makes the animation decorative | n/a |
| `playing` | boolean | none | Controlled playback; when written it owns the state | n/a |
| `defaultPlaying` | boolean | false | Initial playback only when `playing` is not written | n/a |
| `loop` | boolean | false | Repeat within the segment forever | n/a |
| `speed` | number | `1` | Playback rate, `0.25` to `4` | Clamps to `1` with a dev diagnostic |
| `segmentStart`, `segmentEnd` | number (frames) | whole composition | The played range | Start after end falls back to the whole composition |
| `marker` | text | none | A named marker range from the document | Unknown marker falls back to the whole composition with a dev diagnostic |
| `fit` | `contain`, `cover`, `fill` | `contain` | Maps the composition box into the node box | Falls back to `contain` |
| `onComplete` | `() => void` | none | Called once when a non-looping play reaches its end | n/a |
| `onError` | `(error) => void` | none | Called once when decode or rasterization fails | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | `src` MUST name an embedded asset whose bytes are a Lottie `.json` document; v1 MUST NOT read the filesystem or a network URL at run time and MUST NOT accept `.lottie` (dotLottie). | Rendering input must be deterministic, offline and pinned with the binary ([resource-lifecycle-v1](../resource-lifecycle-v1.md)); dotLottie needs a ZIP reader the decoder does not have. |
| FR2 | Decoding MUST run off the UI thread through the async runtime with documented limits (input bytes, frames, layers); a failure MUST call `onError` once and MUST leave a stable, empty box, never throw or crash. | Animation JSON is untrusted authoring data; every other decoder seam returns a value ([image_loader](../../../include/tessera/rendering/image/image_loader.hpp) is the model). |
| FR3 | Playback MUST advance on the fixed-step simulation clock (`RuntimeLoop`), never the wall clock; `playing: false` MUST hold the current frame and advance none. | Determinism and the `ManualClock` tests (animation-v1 section 9, ADR-017). |
| FR4 | With `loop` false, reaching the end MUST stop on the final frame (fill forwards) and call `onComplete` once per play; with `loop` true it MUST loop within the segment and MUST NOT call `onComplete`. | Matches the media contract (`onEnded` is not fired when looping) and avoids an unbounded callback stream. |
| FR5 | `speed` MUST scale the frame advance; its closed range is `0.25` to `4` and a value outside it clamps to `1` with a dev diagnostic. | A closed range keeps the tick arithmetic and the goldens predictable. |
| FR6 | `segmentStart`/`segmentEnd` or `marker` MUST restrict playback; a segment without `loop` completes at its end; `marker` wins when both are written. | The decoder exposes both a frame range and a named marker; one precedence rule prevents two owners. |
| FR7 | A paused, finished, reduced-motion, hidden, occluded, off-screen or unmounted player MUST request no frame, no raster decode and no present; resuming MUST continue from the held frame. | Static UI idles at zero presents ([ADR-019](../../../decisions/ADR-019-power-aware-runtime.md)); a scrolled-away animation is static. |
| FR8 | While `MediaContext::prefers_reduced_motion` is true, playback MUST NOT start or advance by itself and the component MUST show one static frame. | The OS preference is one value; `@media`, the runtime clamp and `useReducedMotion()` read it (ADR-090 decision 4). |
| FR9 | Each displayed frame SHOULD rasterize at most once per `(asset, frame, size, scale)` and reuse a bounded cache; a resize or a device-scale change MAY rasterize again at the new size. | Rasterizing per draw would be the whole cost of the animation; the vector and image paths already cache this way. |
| FR10 | `fit` MUST map the composition's authored width/height into the node's content box; `contain` preserves the aspect ratio and leaves the rest transparent. | The document owns the aspect; the component must not distort it by default. |

| State | Carried by | Painted by |
|---|---|---|
| decoding | no frame yet; `ti-lottie-decoding` | nothing (the node's own background) |
| paused | `playing="false"`; `ti-lottie-paused` | the held frame |
| playing | `ti-lottie-playing` (proposed class; no `data-*` path yet) | the sampled frame |
| completed | fill-forwards frame; `ti-lottie-completed` | the final frame |
| reduced motion | `prefers-reduced-motion` applies; `ti-lottie-static` | one static frame |
| suspended | hidden, occluded or off-screen; no class | the last painted frame (no present) |
| error | `ti-lottie-error` | nothing; the box keeps its size |

| Id | Rule |
|---|---|
| ORD1 | Reduced motion beats `playing`, `defaultPlaying` and `loop`: no playback, one frame. |
| ORD2 | Hidden, occluded or off-screen beats playback: the player suspends without changing `playing`. |
| ORD3 | `loop` beats completion: no `onComplete` while looping, including a looping segment. |
| ORD4 | `marker` beats `segmentStart`/`segmentEnd` when both are written. |
| ORD5 | `playing: false` beats `speed` and `loop`: neither can advance a paused player. |
| AV1 | A theme may change the box size, the corner radius, the background behind a transparent frame and the clip. It may not recolour the authored frames, change their timing, or change which states exist. |
| AV2 | A decoder backend may rasterize differently from the reference player within the golden tolerance; a fixed-instant frame is the contract, not a byte sequence. |
| PR1 | A playing Lottie MUST allocate nothing per frame on a cache hit; a newly displayed frame may allocate only when it is rasterized. |
| PR2 | Decode and rasterization MUST run off the UI thread; completions arrive at a frame boundary, and no detached task outlives the component. |
| PR3 | A paused, static or off-screen Lottie MUST request no frame, so a page of still illustrations idles with zero presents. |
| PR4 | Every cache (decoded document, rasterized frames, textures) MUST be a bounded LRU with an explicit byte budget, like `SvgDocumentCache` and `ImageTextureCache`; the default number is set after the decoder spike, not invented here. |
| PR5 | A frame change MUST damage only the node's content box and MUST NOT relayout the page. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A non-empty `label` makes the component an `img` named by it; the rendered frame is `aria-hidden`, so the tree holds one image. | 1.1.1, 4.1.2 |
| AR2 | An empty `label` makes the component decorative: `aria-hidden`, absent from the tree. | 1.1.1 |
| AR3 | The library MUST NOT autoplay by default (`defaultPlaying: false`); an app that autoplays or loops motion for more than 5 seconds MUST have a pause mechanism, which `playing` provides. | 2.2.2 |
| AR4 | The reduced-motion hold (FR8) MUST apply without the app opting in. | 2.3.3 |
| AR5 | The component MUST NOT add flashing or blinking of its own; authored content that flashes more than three times per second is an asset-review concern, not something the component can correct. | 2.3.1 |
| AR6 | The animation MUST NOT be the only carrier of information; an app whose meaning depends on a frame MUST pair it with text, and `label` names the image. | 1.1.1, 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `lottie` | target | The host box; carries `fit`, the state classes and the decoded frame's texture. |
| frame | none (reason: intentional) | A rasterized frame is drawing content, not a node; it is not themeable or addressable. |
| error fallback | none (reason: unsettled) | Whether a failed animation shows a message or nothing is undecided (section 10). |

- **Attributes:** `role="img"` with a name, or `aria-hidden`; the proposed state classes
  `ti-lottie-playing`, `ti-lottie-paused`, `ti-lottie-completed`, `ti-lottie-error`. There is no
  `data-*` setter yet (the ADR-064 item 5 gap shared with every component spec).
- **Variables:** `--lottie-radius` (default `0`), `--lottie-background` (default `transparent`).
- **Theme keys:** `base`, `state:error`.
- **Tokens read:** none by default; the box is transparent and the app's own CSS paints behind it.

## 7. Relationships

- **Composes:** nothing; a Lottie is a leaf. If it must be clickable, the app wraps it in a Button.
- **Hooks:** `useReducedMotion()` (implemented, #1316, ADR-090 decision 4). No animator hook exists
  or is added: ADR-090 rejects per-frame app hooks, so the engine owns the tick.
- **Rendering seam:** a decoder backend behind a `LottieRenderer` interface, modeled on
  `PathRasterizer`/`SvgDocumentCache`: the third-party header stays in one adapter and the layering
  gate in `src/rendering/path/CMakeLists.txt` is extended to it. The output is RGBA8 uploaded
  through the RHI and drawn as a texture, because `PaintKind` is static `Text`, `Vector`, `Image`.
- **Families:** Content (nearest; see the note above). Distinct from AnimatedIcon (SVG SMIL at build
  time) and Image (a still raster); the closest shipped media is `Image`.
- **Layers:** none. A Lottie inside an overlay or a scroll view is that container's concern.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | Evidence gap: no component and no decoder; asset import is `asset_image`/`project_images` | decoding | Reads a file at run time |
| FR2 | Evidence gap: no decoder; the limit-and-value pattern is `image_loader`, `svg_loader` | decoding, error | Throw, crash or unbounded allocation |
| FR3 | Evidence gap: no component; the clock half is `runtime_loop`, `animation_loop` | playing, paused | Frame advances on wall time |
| FR4 | Evidence gap: no component; callback semantics are `animation_callback`, `animation_event` | completed, looping | `onComplete` twice or while looping |
| FR5 | Evidence gap: no component | playing | Speed ignored or unbounded |
| FR6 | Evidence gap: no component; the decoder API has `segment`/marker | segment, marker | Marker ignored or both applied |
| FR7 | Evidence gap: no component. Host halves: `app_idle`, `app_window_occluded`, `app_window_occluded_config`, `paint_cull`; no node-level on-screen signal exists | suspended | Frames while hidden or scrolled away |
| FR8 | Evidence gap: no component. Flag and clamp halves: `animation_reduced_motion`, `reduced_motion_host`, `app_host_appearance` | reduced motion | Animates under the preference |
| FR9 | Evidence gap: no cache; the pattern is `image_texture_cache`, `path_texture_cache`, `svg_document_cache`, `cache_growth` | resize, repeat | Re-rasterizes every draw |
| FR10 | Evidence gap: no golden | all | Distorted aspect ratio |
| AR1, AR2 | Evidence gap: no component; the icon precedent is `library_icon_runtime` | named, decorative | Unnamed image in the tree |
| AR3 | Evidence gap: no default to test; the policy is ADR-019 | autoplay | Motion without intent |
| AR4 | Evidence gap: no component; the hook is `reduced_motion_parity` | reduced motion | App must opt in |
| AR5 | Evidence gap: no asset lint | flashing content | Component adds a flash |
| AR6 | Evidence gap: no accessibility snapshot | named | Motion-only meaning |
| ORD1 | Evidence gap: no component; the precedence is the runtime's | reduced + playing | Both apply |
| ORD2 | Evidence gap: no component | hidden + playing | Present while hidden |
| ORD3 | Evidence gap: no component | looping | Completion fires |
| ORD4 | Evidence gap: no component | marker + segment | Both applied |
| ORD5 | Evidence gap: no component | paused + speed | Speed advances |
| AV1 | Evidence gap: no gallery page or golden | all themes | Theme recolours frames |
| AV2 | Evidence gap: no golden or parity page | fixed instants | Frame drifts past tolerance |
| PR1 | Evidence gap: no allocation test; the pattern is `behavior_allocation` | playing (cache hit) | Allocation per frame |
| PR2 | Evidence gap: no async decode | decoding | Decode on the UI thread |
| PR3 | Evidence gap: no component; the host half is `app_idle` | paused | Present while static |
| PR4 | Evidence gap: no cache; `scripts/check_memory_budget.py` has no row | all | Unbounded growth |
| PR5 | Evidence gap: no component; the damage half is `damage_pass`, `redraw_plan` | playing | Relayout per frame |

Goldens, when they exist, follow [golden-tests-v1](../golden-tests-v1.md) and #1312: one PNG contact
sheet per scene at fixed instants (0, 25 %, 50 %, 100 %, after fill, paused, reduced motion), from
lavapipe, under `tests/golden/gpu/`, with proposed ctest names `lottie_golden_<scene>`.

## 9. Current state

No `packages/tessera-ui/Lottie.tsx` or `lottie.css` exists, and no engine code mentions Lottie. There
is no component, no decoder, no test and no golden; every section 8 row is an evidence gap, not a
missing tweak.

Gaps against sections 3 to 6:

- **No decoder is built.** ThorVG v1.1.3 is already a pinned MIT dependency
  ([dependencies.md](../dependencies.md), [ADR-057](../../../decisions/ADR-057-vector-paths-thorvg-default-and-exit.md)),
  and its source tree has `src/loaders/lottie/` (about 8.3 k lines / 296 KiB of loader `.cpp`
  sources; 6.4 MiB for the directory with RapidJSON and JerryScript). The
  local wrapper `cmake/ThorVG.cmake` writes a `config.h` with only the SVG and raw loaders and globs
  only those directories, so the Lottie loader is **not compiled today**. Upstream's default meson
  `loaders` already includes `lottie`.
- **A Lottie decoder is a new dependency-scope decision either way.** Enabling ThorVG's loader adds
  RapidJSON (MIT, vendored in that directory) and, only for Lottie Expressions, JerryScript
  (Apache-2.0, 5.2 MiB of source). Both licenses are permissive and on the allowlist, but
  `docs/specs/dependencies.md` has no row for either, `THIRD_PARTY_NOTICES.md` has no entry, and
  `scripts/check_dependencies.py` requires a notice for every production-linked component. The
  alternative decoder would be a new pinned fetch under `scripts/check_pins.py`. Either way the
  size, build-time and determinism evidence ADR-057 asks for does not exist yet.
- **The no-ThorVG build has no backend.** `-DTESSERA_ENABLE_THORVG=OFF` is the Windows CI lane's
  configuration and a supported user configuration; a Lottie component there must report the asset
  as unsupported (`onError`), not fail to build.
- **dotLottie is not in the decoder.** ThorVG 1.1.3 has no `.lottie`/ZIP handling; its README only
  says the separate dotLottie player uses ThorVG. A `.lottie` file needs a ZIP reader and a manifest
  parser before FR1 can be relaxed.
- **No animated-frame paint path.** `PaintKind` is `Text`, `Vector`, `Image`; an image is a static
  embedded asset, and the paint pass emits a draw per resolved node. There is no seam that turns
  "frame N of asset A at size S" into a texture the paint pass draws, and no `LottieRenderer`
  interface. The `PathTextureCache`/`ImageTextureCache` pattern is the design to copy.
- **No per-node on-screen signal.** Paint-pass culling (issue #487, `paint_cull`) happens after
  layout and does not feed back into the animation runtime, and the window-level occlusion pause
  (`pause_when_occluded`, `app_window_occluded`) covers the whole window. A Lottie scrolled out of a
  Scroll view stays "visible" in the scene and would keep requesting frames until such a signal
  exists (FR7, ORD2).
- **Reduced motion does not reach a non-CSS player.** `AnimationRuntime::set_reduced_motion` clamps
  CSS animations and springs; a Lottie player is neither, so it must read
  `MediaContext::prefers_reduced_motion` itself (FR8). `useReducedMotion()` exists (#1316) but the
  engine-side player would read the context directly.
- **No asset type for JSON.** `project_images` imports raster assets and `tessera_embed_assets`
  embeds arbitrary bytes, but a `src` prop has no declared asset kind, so the compiler cannot check
  that the named asset is a Lottie document.
- **No golden format yet.** #1312 (fixed-instant contact sheets) is open; #1323 is the component
  issue.

## 10. Decisions and open questions

- **DEC1:** The decoder candidate is ThorVG's own Lottie loader, because ThorVG is already pinned
  MIT, already behind the path seam, and already built on the Linux lane; adding RapidJSON is a
  transitive of that same archive. Alternatives not chosen here: a separate C++ Lottie library
  (new pin, new size/license evidence), lottie-web (a JS runtime, rejected by
  [ADR-024](../../../decisions/ADR-024-native-first-boundaries.md)), writing a decoder (out of
  scope), Skia (no Lottie loader). This is a candidate, not an accepted dependency.
- **DEC2:** `defaultPlaying` is `false`: the library adds no motion without an explicit opt-in,
  matching the power-aware default (ADR-019), the reduced-motion rule and WCAG 2.2.2.
- **DEC3:** There is no `autoplay` prop even though the issue names one; `defaultPlaying` is the
  same concept under the controlled/uncontrolled naming every other library component uses (the
  media spec's `playing`/`defaultPlaying` pair).
- **DEC4:** Reduced motion holds one frame, not "animate slower"; the frame is the first by default,
  because a decorative loop's first frame is its poster and its last frame is an arbitrary pose.
  The choice between first and last is open (below).
- **DEC5:** Off-screen suspension is the runtime's job, not the component's: the component exposes
  `playing`, and a visibility signal (window state, cull result or a future observer) pauses it.
- **DEC6:** dotLottie is deferred; v1 reads `.json` only.
- **DEC7:** A frame is rasterized to a texture and cached, mirroring the image path, rather than
  rebuilt into path geometry per frame.
- **DEC8:** `family: Content` and `tier: 5` are the nearest template values, not catalogue
  membership: ADR-064's 28 components do not include Lottie and its tier 5 is collections.
- **Open:** which decoder, and whether ThorVG's loader is accepted as a dependency in its own right
  (RapidJSON and JerryScript need notice and dependency rows; expressions may stay off).
- **Open:** whether Lottie is stage 5 in the sense of `component-library.md`, whether it is a
  catalogue tier at all, and whether it ships in v1; the current answer to each is "no" (it is
  post-V1 in the widget-set note and absent from ADR-064's catalogue).
- **Open:** first or last frame under reduced motion, and whether that is a prop or a fixed rule.
- **Open:** the memory budget number (frames cached per animation, total raster bytes) and whether
  the cache is per component, per window or process-wide.
- **Open:** whether a failed decode shows a fallback part or nothing, and whether `onError` is
  required before the component can ship.
- **Open:** segment units (compositions are frame-based, app authors think in seconds) and whether
  marker names, frames or normalized `0..1` values are the public surface.
- **Open:** Lottie Expressions support (JerryScript) on or off; off is smaller and more
  deterministic, and a file that needs them would render the base animation.
