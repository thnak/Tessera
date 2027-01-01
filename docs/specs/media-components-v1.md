# Media components v1: Video and AudioPlayer

Status: proposed for V1 (component library stage 5, [`component-library.md`](../design/component-library.md)
section 8; [ADR-138](../../decisions/ADR-138-media-engine.md), Accepted 2026-12-15, moves these
components into V1 and supersedes decision 2: HLS and DASH with ABR are in V1). The component state
machine, the HTML lowering, code generation and the library chrome are in-tree
(`include/tessera/ui/media/`, `src/compiler/lowering/src/node_media.cpp`,
`src/compiler/codegen/src/nodes/emit_media.cpp`, `src/ui/media/view/`), and Windows plays files and
progressive `https` sources ([`windows.md`](../design/media-engine/windows.md)). Linux plays them through
GStreamer, without sound yet ([`linux.md`](../design/media-engine/linux.md)). The other platforms and
the streaming engine follow ADR-138 section 11. Builds on the ownership table and `MediaService` contract of
[`media-and-export.md`](../design/media-and-export.md) section 6.1, on
[`custom-elements-v1.md`](custom-elements-v1.md) (the video surface),
[`resource-lifecycle-v1.md`](resource-lifecycle-v1.md) and
[`accessibility-v1.md`](accessibility-v1.md). The engine design underneath this contract is
[`../design/media-engine/`](../design/media-engine/README.md) (source selection,
`SourceSelectionPolicy` vs `PlaybackExecutionPolicy` as independent policies, processing/ML
via the appfw service registry, resources).

Terms: **external texture** is a GPU texture whose pixels come from a platform decoder, not from
Tessera's own draw calls. **Surface** is the element that shows the decoded frames. **Handle** is
the `MediaHandle` of an open source. **Pacer** is the frame pacer that schedules frames
([`dirty-rendering.md`](../design/dirty-rendering.md)). See also the [glossary](../reference/glossary.md).

## 1. Goals and non-goals

Goals:

- `Video` and `AudioPlayer` as library components with typed props, events and a ref, on top of
  `MediaService`; no decoder, audio device or OS handle is visible to application code.
- Static UI still idles: a paused or hidden player causes zero presents and no decode.
- Deterministic tests with a fake decoder and the manual clock.
- Adaptive streaming (HLS, DASH) and live streams through the ADR-138 streaming engine, with
  quality, audio-rendition, rate and live controls in the library chrome (decisions 6 to 13).

Non-goals (not in this spec): DRM, live capture (camera, microphone, screen recording), editing,
picture-in-picture, casting. Each needs its own spec.

## 2. Components

| Component | Draws | Built from |
|---|---|---|
| `Video` | the surface, optional poster, optional controls | `VideoSurface` custom element + `MediaService` |
| `AudioPlayer` | controls only (no surface) | `MediaService` |

`VideoSurface` is a custom element ([ADR-028](../../decisions/ADR-028-custom-native-elements.md))
that owns the external texture and nothing else. Resizing, occlusion and device loss follow the
custom element rules; after device loss the surface shows the poster until the next decoded frame.

## 3. Props

| Prop | Type | Default | Notes |
|---|---|---|---|
| `sources` | list of `{src, type}` | required (or `src`) | Tried in order with fallback (#1301); `type` may carry codecs. `src` is shorthand for one source. A `src` is an asset id, a file path, or an `https` URL through the network stack of [`networking-v1.md`](networking-v1.md) |
| `playing` / `defaultPlaying` | bool | `false` | Controlled / uncontrolled pair; never both |
| `position` / `defaultPosition` | seconds | `0` | Same pair rule; controlled position seeks on change |
| `volume`, `muted` | `0..1`, bool | `1`, `false` | |
| `loop` | bool | `false` | |
| `rate` | number | `1` | Only `1` in the first release (decision 14); another value keeps 1x with a diagnostic |
| `preload` | `none`, `metadata`, `auto` | `metadata` | A hint; section 3.1 |
| `quality` | `"auto"` or a variant id | `"auto"` | Adaptive sources only. `"auto"` is ABR; a variant id pins ABR to that variant. Ignored for a progressive source |
| `audioTrack` | rendition id | the manifest default | Adaptive sources with more than one audio rendition |
| `fit` | `contain`, `cover`, `fill` | `contain` | `Video` only |
| `poster` | image source | none | Shown before the first frame and after device loss |
| `controls` | bool | `true` | Library chrome built from parts (below); `false` for custom controls |
| `label` | string (i18n key) | required | Accessible name |

`sources` is an array literal of `{ src, type }` string literals; one source that changes at run time
is `src={url}`. A literal `playing` or `position` cannot follow the element, so it is the initial
value: the chrome can still pause a `playing={true}`. A `Video` or `AudioPlayer` directly inside a
`.map` template is a build error; render a component that holds it per item.

`autoplay` is not a prop: starting playback is `playing`. A source with an audio track never
starts by itself; set `muted` first (the same rule as browsers) so a screen never makes sound
without user intent ([`media-and-export.md`](../design/media-and-export.md) audio focus rule).

### 3.1 Preload

`preload` is a hint (decision 7). The modes:

| `preload` | Progressive file | HLS/DASH | Decoder | Under pressure |
|---|---|---|---|---|
| `none` | not opened, no network | nothing fetched | not created | — |
| `metadata` | container header read, then `onReady` | manifest plus the init segment of the first variant; no media segment | **not created**, so no hardware decoder slot is held; the poster is shown | — |
| `auto` | prefetch up to the buffer goal | also the first media segments | created; the first frame is decoded and shown instead of the poster | the prefetch is reclaimable (P2, [heavy-memory-v1](heavy-memory-v1.md) section 7) and may be trimmed back to the `metadata` state |

The resource governor (ADR-138 section 9) may lower `auto` to `metadata` when the player is hidden,
when resources are short, or when the concurrent-decoder limit is reached; each downgrade emits one
diagnostic naming the player and the reason. `play()` always opens whatever is still missing.

### 3.2 HTML attribute mapping

`<video>` and `<audio>`, with `<source src type>` children, lower onto these components (#1301):

| Attribute | Lowers to |
|---|---|
| `src`, `<source>` | `sources` |
| `controls`, `loop`, `muted`, `poster`, `preload` | the prop of the same name; without `controls` no chrome is drawn, as in HTML |
| `defaultMuted` | uncontrolled `muted` |
| `currentTime` | `position` |
| `width`, `height` | layout size |
| `autoplay`, `autoPlay` | `playing`, only together with `muted`; otherwise a diagnostic |
| `playsInline`, `crossorigin`, `controlslist`, `disablePictureInPicture`, `disableRemotePlayback` | ignored, one build-time diagnostic each (decision 12) |
| `<track>` | deferred (decision 3) |

## 4. Events

| Event | Payload | Rule |
|---|---|---|
| `onReady` | `{duration, width, height, isLive, qualities, audioTracks}` | Once per opened source. `width` and `height` are the upright picture's, whatever way the file stores it. `duration` is infinite for a live source; `qualities` and `audioTracks` are empty for a progressive one |
| `onPlayingChange` | `{playing}` | Includes platform interruptions (audio focus loss) |
| `onTimeUpdate` | `{position, duration, buffered, seekable, liveLatency}` | At most 4 per second, and not at all while paused. `liveLatency` is the distance behind the live edge, absent for a non-live source |
| `onBuffering` | `{buffering}` | Playback waits for data |
| `onStalled` | `{stalled}` | The network made no progress past a threshold; distinct from `onBuffering`, which can be true while data still flows |
| `onProgress` | `{buffered}` | Download progress; at most 4 per second |
| `onSeeking` / `onSeeked` | `{position}` | Start and end of one seek, from a prop, the ref or the chrome |
| `onRateChange` | `{rate}` | Includes changes from the chrome |
| `onQualityChange` | `{quality, variant}` | `quality` is the requested value, `variant` the one ABR is playing |
| `onAudioTrackChange` | `{audioTrack}` | |
| `onEnded` | none | Not fired when `loop` is true |
| `onVolumeChange` | `{volume, muted}` | |
| `onError` | `MediaError` | Section 7 |

Every event but `onEnded` passes one record, `MediaEvent`. The table names the fields each event
fills; the others keep their defaults. Two names differ from the table: `seekable` is the pair
`seekableStart`/`seekableEnd`, and `MediaError` is `code` and `message`. `liveLatency` is 0 for a source
that is not live. The lists `qualities` and `audioTracks` of `onReady` are not in the record yet; they
come with the streaming round.

Events are asynchronous completions drained by the runtime loop; none runs on a decoder thread.

## 5. Ref

`play()`, `pause()`, `seek(seconds)` return the `Task<Status>` of `MediaService`. They are the
only imperative surface; every other state is a prop. The C++ side exists on `MediaBinding`; a TSX
`ref` does not reach it yet.

## 6. Lifecycle, threading, power

- The handle opens when the component mounts (or on first play for `preload="none"`) and closes on
  unmount. Closing cancels pending opens and seeks; a completion arriving after unmount is dropped.
- Decode and audio output run off the UI thread; frames arrive as external-texture updates. No
  frame is copied through the CPU on the frame path.
- While `playing`, the pacer wakes at the video frame cadence, capped to the display rate. Paused,
  ended, hidden or occluded: no wake, no decode, no present (render-on-demand).
- Background playback and audio focus follow platform policy. Focus loss pauses (or ducks for
  transient loss); the player never resumes without user intent.

## 7. Errors

`MediaError{code, message}` with codes `source_not_found`, `network`, `unsupported_format`,
`decode_failed`, `permission_denied`, `device_lost`. All are recoverable by changing `src` or
retrying `play()`; none throws ([`error-model-v1.md`](error-model-v1.md)). The library chrome shows
an explicit error state with a retry button, not a blank surface.

## 8. Styling parts and accessibility

Parts ([ADR-047](../../decisions/ADR-047-component-library-layers-and-design-language.md)):
`surface`, `poster`, `controls`, `play-button`, `seek-bar`, `seek-thumb`, `time`, `volume`,
`fullscreen-button`, `error`, `rate-menu`, `quality-menu`, `audio-track-menu`, `live-button`,
`live-latency`. Part names are public API. The look is `packages/tessera-ui/media.css`, which reads the
[MediaTheme](components/MediaTheme.md) variables; `rate-menu`, `quality-menu` and `audio-track-menu`
are not built yet. The quality and audio-track menus are shown only when the
source offers more than one choice; the live parts only for a live source.

- The component has role `group` with the `label`; the controls follow the toggle/slider
  accessibility contract (`play-button` is a toggle, `seek-bar` is a slider with value text such as
  "1:05 of 3:20").
- Keyboard when focused: Space toggles, Left/Right seek 5 s, Up/Down volume, `m` mutes, `f`
  toggles fullscreen where the platform has it.
- Reduced motion: control fades become cross-fades with no movement; auto-hiding controls stay
  visible while focus is inside them.
- Captions: text tracks are deferred (decision 3); until then the app draws
  captions as ordinary `Text` over the surface.
- Menus (`rate-menu`, hidden while 1x is the only rate; `quality-menu` with "Auto" first;
  `audio-track-menu`) follow the menu accessibility contract and announce the selected item.

### 8.1 Live streams

For a live source, `duration` is infinite and the `seek-bar` spans the live window (`seekable`), not
zero to duration. `live-latency` shows how far playback is behind the live edge, and `live-button`
seeks to the edge (it reads as pressed while playback is at the edge). Pausing a live stream keeps
the position inside the window until the window moves past it; playback then resumes at the oldest
available point with one `onSeeked`. `loop` and `onEnded` do not apply to a live source.

## 9. Testing

- Unit: state machine (idle, opening, ready, playing, buffering, ended, error) against a fake
  decoder and audio sink with a deterministic playback clock; interruption and unmount races.
- Headless: the semantics snapshot shows role, label, slider value text; scripted keyboard play,
  pause, seek.
- Golden: `Video` with the fake decoder emitting a fixed test pattern per frame index; default,
  dark and high-contrast themes, with and without controls.
- Power: a paused player records zero presents over N idle ticks.
- Preload: per mode against the fake provider (no decoder created for `metadata`); the governor
  downgrade from `auto` with its diagnostic.
- Streaming: quality pin and unpin, audio-rendition switch, the live window seek and return to the
  live edge, each with its event; `onStalled` against a scripted network that stops progressing.
- Lowering: one diagnostic per ignored HTML attribute (section 3.2).

## 10. Decisions

Decided by the owner on 2026-11-13:

1. **Codecs.** Guaranteed on Windows, macOS, iOS and Android: MP4 with H.264 video, AAC audio and
   MP3, decoded by the platform. WebM, VP9 and Opus work where the platform decodes them. Linux is
   best effort through the optional GStreamer service; the app must handle `unsupported_format`.
2. ~~**Adaptive streaming** is not in the first release.~~ Superseded by
   [ADR-138](../../decisions/ADR-138-media-engine.md) section 5 (2026-12-15): HLS and DASH with ABR
   are in V1, through the Tessera streaming engine.
3. **Text tracks** (a WebVTT subset, mapped to accessibility) and the `<track>` element come after V1
   (owner, 2026-12-30, [#1908](https://github.com/thnak/Tessera/issues/1908)); until then the app draws
   captions as `Text`.
4. **Fullscreen** reuses the window fullscreen operation of
   [`window-chrome-v1.md`](window-chrome-v1.md); `Video` has no fullscreen logic of its own.
5. **Web target:** `Video` uses an `HTMLVideoElement` imported as a WebGPU external texture, with
   the same props and events as native.

Decided by the owner on 2026-12-15 (#1793):

6. **`preload="metadata"` creates no decoder**; the poster stays until play (section 3.1).
7. **`preload` is a hint**: the governor may lower `auto` to `metadata`, with a diagnostic.
8. **Quality** is the `quality` prop, `onQualityChange` and a `quality-menu` part.
9. **Live** is fully supported in the chrome: live-window seek bar, `live-button`, `live-latency`
   (section 8.1).
10. **Audio renditions** are the `audioTrack` prop, `onAudioTrackChange` and an `audio-track-menu`
    part.
11. **New events**: `onSeeking`/`onSeeked`, `onRateChange`, `onProgress`, `onStalled`.
12. **HTML attributes without a native meaning** are ignored with one build-time diagnostic each.
13. **Rate** has a `rate-menu` part in the chrome.

Decided by the owner on 2026-12-22:

14. **1x only at first.** Any other `rate` is unsupported: the player keeps 1x and logs one
    `TESSERA_MEDIA_RATE_UNSUPPORTED`; `onRateChange` does not fire and the `rate-menu` is not shown.
    Rates of `0.5..2` need a pitch-keeping time-stretch and come later.
15. **First round: Windows**, local and progressive files with sound, through Media Foundation and
    WASAPI. Linux (GStreamer) and HLS/DASH follow in later rounds.
