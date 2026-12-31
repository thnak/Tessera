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
implementation: partial
verified_by: [lottie, codegen_lottie_tsx_runtime, app_window_lottie]
```

The template's family list has no Media family, so `Content` (the family Icon uses) is the nearest
one; the decoder is a new dependency decision (section 9). `tier: 5` names the component-library
stage, not ADR-064 tier 5; both points are open in section 10.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `src`, `label`, `playing`, `defaultPlaying`, `autoPlay`, `loop`, `speed`, `segmentStart`, `segmentEnd`, `marker`, `fit`, `onComplete`, `onError` | section 3 |
| Playback | Advances on the fixed-step clock; paused, finished and reduced-motion states hold one frame | FR3 to FR6 |
| Render-on-demand | A paused, off-screen, hidden or unmounted player requests no frame, no raster and no present | FR7, PR3 |
| Reduced motion | Shows one static frame and never advances by itself | FR8, ORD1 |
| Accessibility | Named `img` or decorative `aria-hidden`; no autoplay by default; a long loop needs a pause path | AR1 to AR6 |
| Theming | One target (`lottie`); the frames are authored, so a theme sizes and clips, never recolours | AV1 |
| Compatibility | A prop name, a closed value or a part name is never removed in a minor release | section 10 |
| Dependency | ThorVG's Lottie loader, linked only where used ([ADR-154](../../../decisions/ADR-154-lottie-through-thorvg.md)); a ThorVG-off build reports `unsupported` | section 9 |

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
| `src` | embedded asset name of a `.lottie.json` document under `assets.images` | required | The animation to play | Compile error when missing |
| `label` | text | `""` | Accessible name; empty makes the animation decorative | n/a |
| `playing` | boolean | none | Controlled playback; when written it owns the state | n/a |
| `defaultPlaying` | boolean | false | Initial playback only when `playing` is not written | n/a |
| `autoPlay` | boolean | false | Another name of `defaultPlaying`; writing two of `playing`, `defaultPlaying`, `autoPlay` is a compile error | Compile error |
| `loop` | boolean | false | Repeat within the segment forever | n/a |
| `speed` | number | `1` | Playback rate, `0.25` to `4` | Plays at `1` |
| `segmentStart`, `segmentEnd` | number (frames) | whole composition | The played range | Start after end falls back to the whole composition |
| `marker` | text | none | A named marker range from the document | Unknown marker falls back to the segment props |
| `fit` | `contain`, `cover`, `fill` | `contain` | Maps the composition box into the node box | Falls back to `contain` |
| `onComplete` | `() => void` | none | Called once when a non-looping play reaches its end | n/a |
| `onError` | `() => void` | none | Called once when the document is missing, refused or cannot be decoded | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | `src` MUST name an embedded asset whose bytes are a Lottie `.lottie.json` document; v1 MUST NOT read the filesystem or a network URL at run time and MUST NOT accept `.lottie` (dotLottie). | Rendering input must be deterministic, offline and pinned with the binary ([resource-lifecycle-v1](../resource-lifecycle-v1.md)); dotLottie needs a ZIP reader the decoder does not have. |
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
- **Rendering seam:** a decoder backend behind the `LottieAnimation` interface, modeled on
  `PathRasterizer`/`SvgDocumentCache`: the third-party header stays in one adapter and the layering
  gate in `src/rendering/path/CMakeLists.txt` is extended to it. The output is RGBA8 uploaded
  through the RHI and drawn as a texture, because `PaintKind` is static `Text`, `Vector`, `Image`.
- **Families:** Content (nearest; see the note above). Distinct from AnimatedIcon (SVG SMIL at build
  time) and Image (a still raster); the closest shipped media is `Image`.
- **Layers:** none. A Lottie inside an overlay or a scroll view is that container's concern.

## 8. Verification map

| Rules | Test | What it checks |
|---|---|---|
| FR1, FR2 (limits, errors) | `lottie`, `codegen_lottie_tsx_runtime` | Decode from bytes; byte, nesting, frame and size caps; cycles refused; no file read; `onError` once |
| FR3 to FR6, ORD1, ORD3 to ORD5 | `lottie`, `codegen_lottie_tsx_runtime` | Fixed steps, speed, segment, marker, loop, one `onComplete` |
| FR7, PR3, ORD2 | `codegen_lottie_tsx_runtime`, `lottie_binding`, `app_window_lottie` | Paused, finished, off-screen and unmounted arm no wake, post no task and present nothing |
| FR2, PR2 | `lottie_binding` | Nothing is decoded or drawn until the worker runs; one task at a time; a dropped element's task does nothing |
| FR8, AR4 | `lottie`, `codegen_lottie_tsx_runtime` | Reduced motion holds the first frame |
| FR10, AV2 | `lottie` | `contain` and `fill`; golden contact sheet `tests/golden/lottie/square_sheet.png` |
| AR1, AR2 | `codegen_lottie_tsx_runtime` | A labelled element is an image |

Not covered by a test: FR9 cache reuse, PR1 allocation, PR4, PR5, `cover`, recovery of a real
device (`lottie_binding` only calls the device-lost hook).

## 9. Current state

`<Lottie>` is a compiler intrinsic (IR kind `Lottie`), played by `ui::lottie::LottieBinding`
(`src/ui/lottie`) over the decoder seam `rendering::path::LottieAnimation` (`src/rendering/path`).
The window driver lends it a paint slot, the device and `WindowOptions::image_assets` through
`bind_behaviors`. Give the element a size in CSS: it has no intrinsic size.

```tsx
<Lottie src="assets/anim/spinner.lottie.json" label="Loading" autoPlay loop speed={2} />
```

Differences from sections 3 to 6:

- Decoding and rasterization run on the window group's content thread (FR2, PR2). One task per
  element is in flight, so a slow raster drops frames. A frame is drawn one worker turn after it is
  due, and an element is empty until its first raster: a capture taken before that shows nothing. A
  new size draws the old raster stretched until the new one arrives.
- There is one texture per element and no cache shared between elements (PR4). Memory per element is
  bounded: at most 4 MiB of document and 2048 by 2048 pixels of raster, held as the texture, the last
  frame (kept to survive a lost device) and the worker's two buffers, 64 MiB at the cap and 1 MiB at
  256 pixels.
- `onError` carries no error value; no state classes, `--lottie-*` variables or `lottie.css` exist.
- Raster images and text inside a document are not drawn: ThorVG is built without those loaders.
- The web driver lends no content host, so a web build reports `onError`.
- `<Lottie>` inside a list template is a compile error, as `Video` is: render a component per row.
- An element that leaves the screen without any frame being drawn is noticed on the next frame.

## 10. Decisions and open questions

- **DEC1:** ThorVG's Lottie loader, in its own archive
  ([ADR-154](../../../decisions/ADR-154-lottie-through-thorvg.md)); Lottie Expressions stay off.
- **DEC2:** playback starts paused: the library adds no motion without an explicit opt-in
  (ADR-019, WCAG 2.2.2). `autoPlay` is that opt-in under the HTML name the issue uses.
- **DEC3:** reduced motion holds the first frame of the played range.
- **DEC4:** off-screen suspension is the binding's: it reads the scene boxes and scroll ancestors on
  each frame.
- **DEC5:** segments are composition frames; `marker` names a range of the document.
- **DEC6:** dotLottie is deferred; v1 reads `.json` only.
- **Open:** the scope of a shared frame cache and a budget across elements (section 9 gives the
  per-element bound).
- **Open:** whether a failed document shows a fallback part.
- **Open:** whether Lottie is a catalogue tier, and whether it is part of v1.
